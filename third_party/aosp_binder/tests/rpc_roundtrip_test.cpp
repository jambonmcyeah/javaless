// SPDX-License-Identifier: Apache-2.0
// Uses the actual Binder RPC wire implementation, with raw and authenticated TLS
// transports over preconnected Unix sockets. No Binder driver or service manager
// is needed, and the test does not bind/listen on a socket address.
#include <binder/Binder.h>
#include <binder/Parcel.h>
#include <binder/RpcAuth.h>
#include <binder/RpcCertificateVerifier.h>
#include <binder/RpcServer.h>
#include <binder/RpcSession.h>
#include <binder/RpcTransportRaw.h>
#include <binder/RpcTransportTls.h>

#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/nid.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <cerrno>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <expected>
#include <memory>
#include <utility>
#include <sys/socket.h>
#include <unistd.h>

namespace {
struct Failure {
    const char* operation;
    android::status_t status;
};

struct Credentials {
    bssl::UniquePtr<EVP_PKEY> key;
    bssl::UniquePtr<X509> certificate;
};

[[nodiscard]] std::expected<std::shared_ptr<const Credentials>, Failure>
make_credentials() noexcept {
    bssl::UniquePtr<EC_KEY> curve(EC_KEY_new_by_curve_name(NID_X9_62_prime256v1));
    bssl::UniquePtr<EVP_PKEY> key(EVP_PKEY_new());
    bssl::UniquePtr<X509> certificate(X509_new());
    if (!curve || !key || !certificate) {
        return std::unexpected(Failure{"allocate TLS credentials", android::NO_MEMORY});
    }
    if (EC_KEY_generate_key(curve.get()) != 1 ||
        EVP_PKEY_set1_EC_KEY(key.get(), curve.get()) != 1 ||
        X509_set_version(certificate.get(), 2) != 1 ||
        ASN1_INTEGER_set(X509_get_serialNumber(certificate.get()), 1) != 1 ||
        X509_gmtime_adj(X509_get_notBefore(certificate.get()), -60) == nullptr ||
        X509_gmtime_adj(X509_get_notAfter(certificate.get()), 3600) == nullptr ||
        X509_set_pubkey(certificate.get(), key.get()) != 1) {
        return std::unexpected(Failure{"generate TLS credentials", android::UNKNOWN_ERROR});
    }
    auto* subject = X509_get_subject_name(certificate.get());
    constexpr unsigned char name[] = "javaless local RPC test";
    if (subject == nullptr ||
        X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC, name, -1, -1, 0) != 1 ||
        X509_set_issuer_name(certificate.get(), subject) != 1 ||
        X509_sign(certificate.get(), key.get(), EVP_sha256()) <= 0) {
        return std::unexpected(Failure{"sign TLS certificate", android::UNKNOWN_ERROR});
    }
    // Unexpected C++ allocation exceptions are intentionally fatal. BoringSSL's
    // ordinary allocation/status failures above are reported explicitly.
    return std::make_shared<const Credentials>(Credentials{std::move(key), std::move(certificate)});
}

class TestAuth final : public android::RpcAuth {
public:
    explicit TestAuth(std::shared_ptr<const Credentials> credentials) noexcept
        : credentials_(std::move(credentials)) {}

    android::status_t configure(SSL_CTX* context) noexcept override {
        if (SSL_CTX_use_certificate(context, credentials_->certificate.get()) != 1 ||
            SSL_CTX_use_PrivateKey(context, credentials_->key.get()) != 1 ||
            SSL_CTX_check_private_key(context) != 1) return android::UNKNOWN_ERROR;
        return android::OK;
    }

private:
    std::shared_ptr<const Credentials> credentials_;
};

class PinnedCertificateVerifier final : public android::RpcCertificateVerifier {
public:
    explicit PinnedCertificateVerifier(std::shared_ptr<const Credentials> trusted) noexcept
        : trusted_(std::move(trusted)) {}

    android::status_t verify(const SSL* connection, uint8_t* alert) noexcept override {
        bssl::UniquePtr<X509> peer(SSL_get_peer_certificate(connection));
        if (!peer || X509_cmp(peer.get(), trusted_->certificate.get()) != 0) {
            *alert = SSL_AD_BAD_CERTIFICATE;
            return android::PERMISSION_DENIED;
        }
        return android::OK;
    }

private:
    std::shared_ptr<const Credentials> trusted_;
};

using Factory = std::unique_ptr<android::RpcTransportCtxFactory>;

[[nodiscard]] std::expected<Factory, Failure>
make_tls_factory(const std::shared_ptr<const Credentials>& own,
                 const std::shared_ptr<const Credentials>& trusted) noexcept {
    // As above, unexpected C++ allocation exceptions terminate this test.
    auto factory = android::RpcTransportCtxFactoryTls::make(
        std::make_shared<PinnedCertificateVerifier>(trusted), std::make_unique<TestAuth>(own));
    if (!factory) return std::unexpected(Failure{"create TLS factory", android::NO_INIT});
    return factory;
}

class Echo final : public android::BBinder {
    android::status_t onTransact(uint32_t code, const android::Parcel& request,
                                android::Parcel* reply, uint32_t) noexcept override {
        if (code != FIRST_CALL_TRANSACTION) return android::UNKNOWN_TRANSACTION;
        if (!request.isForRpc() || reply == nullptr) return android::BAD_TYPE;
        int32_t value = 0;
        const auto status = request.readInt32(&value);
        if (status != android::OK) return status;
        if (value != 41) return android::BAD_VALUE;
        return reply->writeInt32(42);
    }
};

struct SessionLifetime {
    android::sp<android::RpcServer> server;
    android::sp<android::RpcSession> client;
    bool server_started = false;
    bool client_ready = false;

    ~SessionLifetime() noexcept {
        // Unexpected upstream exceptions are intentionally fatal in this test.
        // Failed setup already rolls the session back; shutdownAndWait requires
        // the trigger/listener installed by a successful setupClient call.
        if (client_ready) (void)client->shutdownAndWait(true);
        if (server_started) (void)server->shutdown();
    }
};

struct SocketPair {
    android::binder::unique_fd client;
    android::binder::unique_fd server;
};

[[nodiscard]] std::expected<SocketPair, Failure> make_socket_pair() noexcept {
    int descriptors[2] = {-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, descriptors) != 0) {
        return std::unexpected(Failure{"create socket pair", -errno});
    }
    return SocketPair{android::binder::unique_fd(descriptors[0]),
                      android::binder::unique_fd(descriptors[1])};
}

[[nodiscard]] std::expected<void, Failure>
send_server_descriptor(int bootstrap, int descriptor) noexcept {
    // The public bootstrap server receives a raw SCM_RIGHTS message containing
    // one connected data FD. TLS applies to that data connection, not this
    // local, test-owned descriptor handoff channel.
    int zero = 0;
    iovec payload{&zero, sizeof(zero)};
    alignas(cmsghdr) std::array<std::byte, CMSG_SPACE(sizeof(int))> control{};
    msghdr message{};
    message.msg_iov = &payload;
    message.msg_iovlen = 1;
    message.msg_control = control.data();
    message.msg_controllen = control.size();
    cmsghdr* header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(header), &descriptor, sizeof(descriptor));
    ssize_t sent;
    do {
        sent = sendmsg(bootstrap, &message, MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);
    if (sent < 0) return std::unexpected(Failure{"send bootstrap descriptor", -errno});
    if (sent != static_cast<ssize_t>(sizeof(zero))) {
        return std::unexpected(Failure{"send complete bootstrap descriptor", android::BAD_VALUE});
    }
    return {};
}

[[nodiscard]] std::expected<void, Failure>
roundtrip(Factory server_factory, Factory client_factory) noexcept {
    // Any unexpected exception from upstream Binder is intentionally fatal;
    // all operational failures below use its native status codes explicitly.
    auto bootstrap = make_socket_pair();
    if (!bootstrap) return std::unexpected(bootstrap.error());
    auto data = make_socket_pair();
    if (!data) return std::unexpected(data.error());
    SessionLifetime lifetime{android::RpcServer::make(std::move(server_factory)),
                             android::RpcSession::make(std::move(client_factory))};
    if (!lifetime.server || !lifetime.client) {
        return std::unexpected(Failure{"create RPC context", android::NO_INIT});
    }
    lifetime.server->setMaxThreads(1);
    lifetime.client->setMaxOutgoingConnections(1);
    lifetime.server->setRootObject(android::sp<Echo>::make());
    const auto setup_server =
        lifetime.server->setupUnixDomainSocketBootstrapServer(std::move(bootstrap->server));
    if (setup_server != android::OK) {
        return std::unexpected(Failure{"set up RPC server", setup_server});
    }
    const auto handoff = send_server_descriptor(bootstrap->client.get(), data->server.get());
    if (!handoff) return std::unexpected(handoff.error());
    data->server.reset();
    lifetime.server->start();
    lifetime.server_started = true;
    // setupPreconnectedClient initializes the shutdown trigger before starting
    // the selected transport's handshake. One connection is enough for this
    // explicitly single-threaded roundtrip, so no additional FD is available.
    const auto setup_client = lifetime.client->setupPreconnectedClient(
        std::move(data->client), []() noexcept -> android::binder::unique_fd { return {}; });
    if (setup_client != android::OK) {
        return std::unexpected(Failure{"set up RPC client", setup_client});
    }
    lifetime.client_ready = true;
    auto remote = lifetime.client->getRootObject();
    if (!remote || remote->localBinder() != nullptr || remote->remoteBinder() == nullptr) {
        return std::unexpected(Failure{"get remote RPC root", android::BAD_TYPE});
    }
    android::Parcel request;
    android::Parcel reply;
    request.markForBinder(remote);
    if (const auto status = request.writeInt32(41); status != android::OK) {
        return std::unexpected(Failure{"write request", status});
    }
    const auto transaction = remote->transact(android::IBinder::FIRST_CALL_TRANSACTION, request, &reply);
    if (transaction != android::OK) {
        return std::unexpected(Failure{"RPC transaction", transaction});
    }
    int32_t response = 0;
    if (const auto status = reply.readInt32(&response); status != android::OK) {
        return std::unexpected(Failure{"read RPC reply", status});
    }
    if (response != 42 || reply.dataAvail() != 0) {
        return std::unexpected(Failure{"validate RPC reply", android::BAD_VALUE});
    }
    return {};
}

int fail(const Failure& error) noexcept {
    std::fprintf(stderr, "%s failed: %d\n", error.operation, error.status);
    return 1;
}
}  // namespace

int main() noexcept {
    alarm(30);  // Bound a broken transport/shutdown in the separate test process.
    auto raw = roundtrip(android::RpcTransportCtxFactoryRaw::make(), android::RpcTransportCtxFactoryRaw::make());
    if (!raw) return fail(raw.error());
    std::puts("RPC raw socket roundtrip: passed");

    auto server_credentials = make_credentials();
    if (!server_credentials) return fail(server_credentials.error());
    auto client_credentials = make_credentials();
    if (!client_credentials) return fail(client_credentials.error());
    auto server_tls = make_tls_factory(*server_credentials, *client_credentials);
    if (!server_tls) return fail(server_tls.error());
    auto client_tls = make_tls_factory(*client_credentials, *server_credentials);
    if (!client_tls) return fail(client_tls.error());
    auto tls = roundtrip(std::move(*server_tls), std::move(*client_tls));
    if (!tls) return fail(tls.error());
    std::puts("RPC mutually pinned TLS roundtrip: passed");
    alarm(0);
    return 0;
}
