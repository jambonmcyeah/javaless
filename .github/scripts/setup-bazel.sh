#!/usr/bin/env bash
# Install the reviewed Bazel binary and identify host tools used by actions.
set -euo pipefail
: "${RUNNER_TEMP:?Temporary directory is required}"
: "${GITHUB_WORKSPACE:?Checkout directory is required}"
: "${JAVA_HOME:?JDK root is required}"
: "${EXECAPP_LLVM_CONFIG:?Run setup-system-llvm.sh first}"
version="$(tr -d '\r\n' < .bazelversion)"
filename="bazel-$version-linux-x86_64"
tools="$RUNNER_TEMP/execapp-bazel"
mkdir -p "$tools/bin" "$RUNNER_TEMP/bazel-cache/repository" "$RUNNER_TEMP/bazel-cache/actions"
curl --fail --show-error --silent --location --retry 3 \
  "https://releases.bazel.build/$version/release/$filename" -o "$tools/$filename"
(
  cd "$tools"
  sha256sum --check "$GITHUB_WORKSPACE/.github/bazel-linux-x86_64.sha256"
)
install -m 0755 "$tools/$filename" "$tools/bin/bazel"
printf '%s\n' "$tools/bin" >> "$GITHUB_PATH"
"$tools/bin/bazel" --version
# The compiler/CMake are host tools. Hash their identity into the action
# environment as well as cache keys, so runner upgrades invalidate results.
identity="$(
  {
    printf 'image=%s\n' "${ImageVersion:-unknown}"
    c++ --version
    cc --version
    cmake --version
    ninja --version
    python3 --version
    "$EXECAPP_LLVM_CONFIG" --version
    "$JAVA_HOME/bin/java" -version 2>&1
    sha256sum "$(command -v c++)" "$(command -v cc)" "$(command -v cmake)" "$(command -v ninja)"
  } | sha256sum | cut -c 1-20
)"
printf 'EXECAPP_HOST_TOOLCHAIN_ID=%s\n' "$identity" >> "$GITHUB_ENV"
printf 'toolchain_id=%s\n' "$identity" >> "$GITHUB_OUTPUT"
