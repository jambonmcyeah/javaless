#!/usr/bin/env bash
# Identify host tools before setup-bazel selects its persistent cache namespace.
set -euo pipefail
: "${JAVA_HOME:?JDK root is required}"
: "${EXECAPP_LLVM_CONFIG:?Run setup-system-llvm.sh first}"
: "${EXECAPP_LLD_PREFIX:?Run setup-system-llvm.sh first}"
: "${CC:?Run setup-system-llvm.sh first}"
: "${CXX:?Run setup-system-llvm.sh first}"
: "${GITHUB_ENV:?GitHub Actions environment file is required}"
: "${GITHUB_OUTPUT:?GitHub Actions output file is required}"
: "${GITHUB_SHA:?Source revision is required}"
: "${GITHUB_RUN_ID:?Workflow run identity is required}"
identity="$(
  set -e
  {
    printf 'image=%s\n' "${ImageVersion:-unknown}"
    printf 'CC=%s\nCXX=%s\n' "$CC" "$CXX"
    "$CXX" --version
    "$CC" --version
    "$CXX" -print-search-dirs
    dpkg-query --show --showformat='${binary:Package}=${Version}\n' \
      clang-21 libclang-cpp21 libllvm21 g++-14 libstdc++-14-dev libstdc++6
    python3 --version
    "$EXECAPP_LLVM_CONFIG" --version
    "$JAVA_HOME/bin/java" -version 2>&1
    sha256sum "$(command -v "$CXX")" "$(command -v "$CC")" \
      "$("$CXX" -print-file-name=libstdc++.so)" "$EXECAPP_LLVM_CONFIG"
    sha256sum "$EXECAPP_LLD_PREFIX/lib/liblldELF.a" \
      "$EXECAPP_LLD_PREFIX/lib/liblldCommon.a" \
      "$EXECAPP_LLD_PREFIX/include/lld/Common/Driver.h" \
      "$EXECAPP_LLD_PREFIX/bin/ld.lld"
  } | sha256sum | cut -c 1-20
)"
printf 'EXECAPP_HOST_TOOLCHAIN_ID=%s\n' "$identity" >> "$GITHUB_ENV"
printf 'toolchain_id=%s\n' "$identity" >> "$GITHUB_OUTPUT"

# setup-bazel adds BUILD files to its disk-cache key, but keys downloaded
# repositories from the dependency manifests alone. A generated empty package
# gives completed build actions a save opportunity on every run without also
# uploading another copy of unchanged dependency archives for every job.
mkdir -p build/ci-cache-key
printf '# Generated disk-cache identity; this package has no build targets.\n# commit=%s\n# run=%s\n# attempt=%s\n# job=%s\n# abi=%s\n' \
  "$GITHUB_SHA" "$GITHUB_RUN_ID" "${GITHUB_RUN_ATTEMPT:-1}" \
  "${GITHUB_JOB:-unknown}" "${ABI:-host}" > build/ci-cache-key/BUILD.bazel
