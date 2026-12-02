#!/usr/bin/env bash
# Identify host tools before setup-bazel selects its persistent cache namespace.
set -euo pipefail
: "${JAVA_HOME:?JDK root is required}"
: "${EXECAPP_LLVM_CONFIG:?Run setup-system-llvm.sh first}"
: "${EXECAPP_LLD_PREFIX:?Run setup-system-llvm.sh first}"
: "${GITHUB_ENV:?GitHub Actions environment file is required}"
: "${GITHUB_OUTPUT:?GitHub Actions output file is required}"
: "${GITHUB_SHA:?Source revision is required}"
: "${GITHUB_RUN_ID:?Workflow run identity is required}"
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
    sha256sum "$(command -v c++)" "$(command -v cc)" \
      "$(command -v cmake)" "$(command -v ninja)" "$EXECAPP_LLVM_CONFIG"
    sha256sum "$EXECAPP_LLD_PREFIX/lib/liblldELF.a" \
      "$EXECAPP_LLD_PREFIX/lib/liblldCommon.a" \
      "$EXECAPP_LLD_PREFIX/include/lld/Common/Driver.h"
  } | sha256sum | cut -c 1-20
)"
printf 'EXECAPP_HOST_TOOLCHAIN_ID=%s\n' "$identity" >> "$GITHUB_ENV"
printf 'toolchain_id=%s\n' "$identity" >> "$GITHUB_OUTPUT"

# setup-bazel restores by a stable namespace prefix, then saves under an input
# hash. Include this run/job marker in that hash so newly completed actions can
# be saved even when BUILD files are unchanged. Host and both ABI jobs each get
# a save opportunity; their repository-cache restore prefix remains shared.
mkdir -p build
printf 'commit=%s\nrun=%s\nattempt=%s\njob=%s\nabi=%s\n' \
  "$GITHUB_SHA" "$GITHUB_RUN_ID" "${GITHUB_RUN_ATTEMPT:-1}" \
  "${GITHUB_JOB:-unknown}" "${ABI:-host}" > build/ci-cache-key.txt
