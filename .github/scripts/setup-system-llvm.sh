#!/usr/bin/env bash
# Keep the host compiler separate from the LLVM/LLD library API used by tests.
# Clang 21 is published by LLVM's signed Ubuntu repository; Ubuntu 24.04 ships
# the GCC 14 C++ standard library and the matching LLVM/LLD 17 development API:
# https://apt.llvm.org/noble/dists/llvm-toolchain-noble-21/
# https://apt.llvm.org/ (repository signing-key fingerprint)
# https://packages.ubuntu.com/noble/g++-14
# https://packages.ubuntu.com/noble/llvm-17-dev
# https://packages.ubuntu.com/noble/liblld-17-dev
set -euo pipefail
: "${GITHUB_ENV:?GitHub Actions environment file is required}"
: "${GITHUB_PATH:?GitHub Actions path file is required}"
: "${RUNNER_TEMP:?GitHub Actions temporary directory is required}"

# The workflow deliberately pins this distribution, including its standard
# library package. Do not silently mix a different distribution's apt sources.
. /etc/os-release
if [[ "${ID:-}" != ubuntu || "${VERSION_CODENAME:-}" != noble ]]; then
  printf 'Host toolchain setup requires Ubuntu 24.04 (noble)\n' >&2
  exit 1
fi

sudo apt-get update
sudo apt-get install --yes --no-install-recommends \
  ca-certificates curl gnupg g++-14 \
  llvm-17-dev llvm-17 lld-17 liblld-17-dev zlib1g-dev libzstd-dev

toolchain_temp="$(mktemp -d "$RUNNER_TEMP/javaless-host-toolchain.XXXXXX")"
trap 'rm -rf "$toolchain_temp"' EXIT
mkdir -m 700 "$toolchain_temp/gnupg"
curl --fail --location --retry 3 --connect-timeout 20 --max-time 120 \
  https://apt.llvm.org/llvm-snapshot.gpg.key \
  --output "$toolchain_temp/llvm.asc"
fingerprint="$(gpg --homedir "$toolchain_temp/gnupg" --batch --with-colons \
  --show-keys "$toolchain_temp/llvm.asc" | awk -F: '$1 == "fpr" && !seen { print $10; seen = 1 }')"
if [[ "$fingerprint" != 6084F3CF814B57C1CF12EFD515CF4D18AF4F7421 ]]; then
  printf 'Unexpected LLVM apt repository signing-key fingerprint: %s\n' "$fingerprint" >&2
  exit 1
fi
sudo install -D -m 0644 "$toolchain_temp/llvm.asc" /etc/apt/keyrings/javaless-llvm.asc
printf '%s\n' \
  'deb [signed-by=/etc/apt/keyrings/javaless-llvm.asc] https://apt.llvm.org/noble/ llvm-toolchain-noble-21 main' \
  | sudo tee /etc/apt/sources.list.d/javaless-llvm-21.list > /dev/null
sudo apt-get update
# Avoid the compiler package's recommended LLVM 21 development/tool bundles:
# the project intentionally consumes the installed LLVM/LLD 17 API instead.
sudo apt-get install --yes --no-install-recommends clang-21

host_cc=/usr/bin/clang-21
host_cxx=/usr/bin/clang++-21
case "$("$host_cxx" -dumpversion)" in
  21.*) ;;
  *) printf 'Expected host Clang 21\n' >&2; exit 1 ;;
esac

# Verify the actual default compiler/library combination that Bazel and the
# direct host-test runners will use, including the required Clang attributes.
cat > "$toolchain_temp/probe.cpp" <<'CPP'
#include <expected>
#include <string>
#include <utility>

static_assert(__cplusplus >= 202400L);
static_assert(__cpp_lib_expected >= 202211L);

class [[clang::trivial_abi]] NativeIdentity final {
public:
    explicit NativeIdentity(int value) noexcept : value_(value) {}
    NativeIdentity(const NativeIdentity&) = delete;
    NativeIdentity(NativeIdentity&& other) noexcept : value_(std::exchange(other.value_, -1)) {}
    ~NativeIdentity() noexcept {}
    [[clang::always_inline]] inline int value() const noexcept { return value_; }
private:
    int value_;
};

[[clang::always_inline]] inline std::expected<int, std::string> checked(int value) noexcept {
    if (value < 0) return std::unexpected(std::string("negative"));
    return value + 1;
}

int main() noexcept {
    NativeIdentity identity{41};
    const auto value = checked(identity.value());
    const auto error = checked(-1);
    return value && *value == 42 && !error && error.error() == "negative" ? 0 : 1;
}
CPP
"$host_cxx" -std=c++2c -O2 -Wall -Wextra -Werror -Wignored-attributes \
  "$toolchain_temp/probe.cpp" -o "$toolchain_temp/probe"
"$toolchain_temp/probe"
"$host_cxx" --version

llvm_config=/usr/bin/llvm-config-17
version="$("$llvm_config" --version)"
case "$version" in
  17.*) ;;
  *) printf 'Expected LLVM 17, found %s\n' "$version" >&2; exit 1 ;;
esac
"$llvm_config" --version
"$("$llvm_config" --bindir)/llvm-tblgen" --version
# The native ELF loader fixtures deliberately use LLD's output. Its development
# archives do not install the ld.lld command, and clang-21 does not find the
# versioned LLVM 17 bin directory through its own installation prefix.
"$("$llvm_config" --bindir)/ld.lld" --version
printf '%s\n' "$("$llvm_config" --bindir)" >> "$GITHUB_PATH"
printf 'CC=%s\nCXX=%s\n' "$host_cc" "$host_cxx" >> "$GITHUB_ENV"
printf 'EXECAPP_LLVM_CONFIG=%s\n' "$llvm_config" >> "$GITHUB_ENV"
printf 'EXECAPP_LLD_PREFIX=%s\n' "$("$llvm_config" --prefix)" >> "$GITHUB_ENV"
