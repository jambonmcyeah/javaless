#include "backend/android17/view/runtime/sdk_input.hpp"

#include <sdk/app/activity_session.hpp>
#include <sdk/view/input_channel.hpp>
#include <sdk/view/input_dispatch.hpp>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace {

namespace input = backend::android17::view::detail;
using Native = backend::android17::view::InputChannel;

int checks = 0;
int failures = 0;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", description);
    }
}

void require(bool condition) noexcept {
    if (!condition) {
        std::fputs("SDK input dispatch fixture failed\n", stderr);
        std::exit(2);
    }
}

class Window final : public sdk::view::Window {
public:
    core::semantic::Extent extent() const noexcept override { return {1, 1}; }
    core::Status redraw() noexcept override { return {}; }
};

class Context final : public sdk::content::Context {
public:
    sdk::view::Window& window() noexcept override { return window_; }
    core::Status finish() noexcept override {
        ++finish_calls;
        if (fail_finish) {
            return std::unexpected(core::Error{core::ErrorCode::permission_denied,
                                               "finish denied", 61});
        }
        return {};
    }
    std::string_view package_name() const noexcept override { return "test.input"; }
    const sdk::os::Capabilities& capabilities() const noexcept override { return capabilities_; }
    int finish_calls = 0;
    bool fail_finish = false;

private:
    Window window_;
    sdk::os::Capabilities capabilities_;
};

class Activity final : public sdk::app::Activity {
public:
    core::Result<bool> on_input(const sdk::view::InputEvent&) noexcept override {
        ++input_calls;
        if (fail_input) {
            return std::unexpected(core::Error{core::ErrorCode::platform_error,
                                               "input failed", 47});
        }
        return input_handled;
    }
    core::Result<bool> on_back() noexcept override {
        ++back_calls;
        if (fail_back) {
            return std::unexpected(core::Error{core::ErrorCode::platform_error,
                                               "back failed", 53});
        }
        return back_handled;
    }
    int input_calls = 0;
    int back_calls = 0;
    bool fail_input = false;
    bool fail_back = false;
    bool input_handled = true;
    bool back_handled = false;
};

struct Fixture {
    Context context;
    Activity activity;
    sdk::app::ActivitySession session{activity, context};
    core::owned<sdk::view::InputChannel<>> channel;
    int publisher = -1;

    Fixture() noexcept {
        int descriptors[2];
        require(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, descriptors) == 0);
        publisher = descriptors[0];
        auto owner = sdk::view::InputChannel<>::adopt_socket(descriptors[1], "SDK input dispatch");
        require(owner.has_value());
        channel = std::move(*owner);
        require(session.create().has_value());
        require(session.resume().has_value());
    }
    ~Fixture() noexcept { close(publisher); }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    void publish() noexcept {
        // Source-pinned FOCUS message: type=3, sequence=23, eventId=1, focused=true.
        const std::array<std::uint8_t, 16> packet{3, 0, 0, 0, 23, 0, 0, 0,
                                                  1, 0, 0, 0, 1, 0, 0, 0};
        require(send(publisher, packet.data(), packet.size(), MSG_DONTWAIT | MSG_NOSIGNAL) ==
                static_cast<ssize_t>(packet.size()));
    }

    void publish_back(bool canceled = false) noexcept {
        // Source-pinned KEY message: UP, public BACK key code, sequence 23.
        std::array<std::uint8_t, 104> packet{};
        packet[4] = 23;
        packet[68] = 1;
        packet[72] = canceled ? 0x20 : 0;
        packet[76] = 4;
        require(send(publisher, packet.data(), packet.size(), MSG_DONTWAIT | MSG_NOSIGNAL) ==
                static_cast<ssize_t>(packet.size()));
    }

    auto dispatch() noexcept {
        return channel->drain([&](const Native::Event& event) noexcept {
            const auto translated = input::to_sdk_input(event);
            require(translated.has_value());
            return sdk::view::dispatch_input(session, context, *translated);
        });
    }

    void acknowledgement(bool handled) noexcept {
        std::array<std::uint8_t, 25> packet{};
        check(recv(publisher, packet.data(), packet.size(), MSG_DONTWAIT) == 24,
              "SDK callback produces one exact FINISHED message");
        check(packet[0] == 2 && packet[4] == 23 && packet[8] == static_cast<std::uint8_t>(handled),
              "FINISHED preserves the sequence and returned handling outcome");
        check(recv(publisher, packet.data(), packet.size(), MSG_DONTWAIT) < 0 &&
                  (errno == EAGAIN || errno == EWOULDBLOCK),
              "SDK callback has no duplicate acknowledgment");
    }
};

static_assert(noexcept(sdk::view::dispatch_input(std::declval<sdk::app::ActivitySession&>(),
                                                 std::declval<sdk::content::Context&>(),
                                                 std::declval<const sdk::view::InputEvent&>())));
static_assert(noexcept(sdk::view::dispatch_back(std::declval<sdk::app::ActivitySession&>(),
                                                std::declval<sdk::content::Context&>())));

void returned_input_failure() noexcept {
    Fixture fixture;
    fixture.activity.fail_input = true;
    fixture.publish();
    const auto result = fixture.channel->drain([&](const Native::Event& event) noexcept {
        const auto translated = input::to_sdk_input(event);
        require(translated.has_value());
        return sdk::view::dispatch_input(fixture.session, fixture.context, *translated);
    });
    check(!result && result.error().index() == 1 &&
              std::get<1>(result.error()).native_code == 47 && std::get<1>(result.error()).message == "input failed",
          "returned SDK input failure crosses the real transport boundary without throwing");
    check(fixture.activity.input_calls == 1, "failed SDK input callback is invoked once");
    fixture.acknowledgement(false);

    fixture.activity.fail_input = false;
    fixture.publish();
    const auto retried = fixture.channel->drain([&](const Native::Event& event) noexcept {
        const auto translated = input::to_sdk_input(event);
        require(translated.has_value());
        return sdk::view::dispatch_input(fixture.session, fixture.context, *translated);
    });
    check(retried.has_value() && fixture.activity.input_calls == 2,
          "transport and lifecycle guard accept a later event after a returned failure");
    fixture.acknowledgement(true);
}

void returned_back_failures() noexcept {
    Fixture failed_back;
    failed_back.activity.fail_back = true;
    failed_back.publish();
    const auto back = failed_back.channel->drain([&](const auto&) noexcept {
        return sdk::view::dispatch_back(failed_back.session, failed_back.context);
    });
    check(!back && back.error().index() == 1 &&
              std::get<1>(back.error()).native_code == 53 && std::get<1>(back.error()).message == "back failed",
          "returned SDK Back failure reaches the transport as a typed callback failure");
    check(failed_back.activity.back_calls == 1 && failed_back.context.finish_calls == 0,
          "failed Back callback does not invoke the default finish operation");
    failed_back.acknowledgement(false);

    Fixture failed_finish;
    failed_finish.context.fail_finish = true;
    failed_finish.publish();
    const auto finish = failed_finish.channel->drain([&](const auto&) noexcept {
        return sdk::view::dispatch_back(failed_finish.session, failed_finish.context);
    });
    check(!finish && finish.error().index() == 1 &&
              std::get<1>(finish.error()).native_code == 61 && std::get<1>(finish.error()).message == "finish denied",
          "default Back finish failure remains recoverable at the transport boundary");
    check(failed_finish.activity.back_calls == 1 && failed_finish.context.finish_calls == 1,
          "unhandled Back invokes finish once");
    failed_finish.acknowledgement(false);

    failed_finish.context.fail_finish = false;
    const auto retry = sdk::view::dispatch_back(failed_finish.session, failed_finish.context);
    check(retry && *retry && failed_finish.context.finish_calls == 2,
          "default Back finish can retry after its returned failure");
    failed_finish.activity.back_handled = true;
    const auto handled = sdk::view::dispatch_back(failed_finish.session, failed_finish.context);
    check(handled && *handled && failed_finish.context.finish_calls == 2,
          "handled Back does not also finish the Activity");
}

void failed_callback_backpressure() noexcept {
    Fixture fixture;
    fixture.activity.fail_back = true;
    const int buffer_size = 1024;
    require(setsockopt(fixture.channel->descriptor(), SOL_SOCKET, SO_SNDBUF,
                      &buffer_size, sizeof(buffer_size)) == 0);
    std::array<std::uint8_t, 32> filler{};
    int filled = 0;
    while (filled < 65536 && send(fixture.channel->descriptor(), filler.data(), filler.size(),
                                  MSG_DONTWAIT | MSG_NOSIGNAL) == static_cast<ssize_t>(filler.size())) {
        ++filled;
    }
    require(filled > 0 && filled < 65536 && (errno == EAGAIN || errno == EWOULDBLOCK));
    fixture.publish();
    const auto result = fixture.channel->drain([&](const auto&) noexcept {
        return sdk::view::dispatch_back(fixture.session, fixture.context);
    });
    check(!result && result.error().index() == 1 && std::get<1>(result.error()).native_code == 53 && fixture.channel->pending_acknowledgement(),
          "returned application failure survives while its unhandled ACK is backpressured");
    int drained = 0;
    while (recv(fixture.publisher, filler.data(), filler.size(), MSG_DONTWAIT) > 0) ++drained;
    require(drained == filled);
    check(fixture.channel->drain([](const Native::Event&) noexcept -> core::Result<bool> { return false; }).has_value() && !fixture.channel->pending_acknowledgement() &&
              fixture.activity.back_calls == 1,
          "pending unhandled ACK retries without repeating the failed application callback");
    fixture.acknowledgement(false);
}

void shared_back_policy() noexcept {
    Fixture fixture;
    fixture.activity.input_handled = false;
    fixture.publish_back();
    check(fixture.dispatch().has_value() && fixture.activity.input_calls == 1 &&
              fixture.activity.back_calls == 1 && fixture.context.finish_calls == 1,
          "portable dispatcher applies default Back after an unhandled key-up");
    fixture.acknowledgement(true);
    fixture.publish_back(true);
    check(fixture.dispatch().has_value() && fixture.activity.input_calls == 2 &&
              fixture.activity.back_calls == 1 && fixture.context.finish_calls == 1,
          "canceled Back key-up does not invoke Back or finish");
    fixture.acknowledgement(false);
    require(fixture.session.pause().has_value());
    fixture.publish();
    check(fixture.dispatch().has_value() && fixture.activity.input_calls == 2,
          "inactive applications receive no input callback");
    fixture.acknowledgement(false);
}

} // namespace

int main() noexcept {
    returned_input_failure();
    returned_back_failures();
    failed_callback_backpressure();
    shared_back_policy();
    std::printf("SDK input dispatch: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
