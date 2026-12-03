#!/usr/bin/env bash
# setup-bazel owns the user bazelrc, Bazelisk, output base and persistent caches.
set -euo pipefail
: "${JAVA_HOME:?JDK root is required}"
: "${EXECAPP_HOST_TOOLCHAIN_ID:?Run identify-host-tools.sh first}"
: "${EXECAPP_LLVM_CONFIG:?Run setup-system-llvm.sh first}"
: "${EXECAPP_LLD_PREFIX:?Run setup-system-llvm.sh first}"
: "${CC:?Run setup-system-llvm.sh first}"
: "${CXX:?Run setup-system-llvm.sh first}"
bazel_command="${1:?A Bazel command is required}"
shift
python_bin="$(dirname "$(command -v python3)")"
compiler_bin="$(dirname "$(command -v "$CXX")")"
action_path="$compiler_bin:$EXECAPP_LLD_PREFIX/bin:$python_bin:$JAVA_HOME/bin:/usr/local/bin:/usr/bin:/bin"
exec bazel \
  "$bazel_command" \
  --repo_env="CC=$CC" \
  --repo_env="CXX=$CXX" \
  --repo_env="BAZEL_COMPILER=clang" \
  --repo_env="EXECAPP_LLVM_CONFIG=$EXECAPP_LLVM_CONFIG" \
  --repo_env="EXECAPP_LLD_PREFIX=$EXECAPP_LLD_PREFIX" \
  --action_env="PATH=$action_path" \
  --action_env="CC=$CC" \
  --action_env="CXX=$CXX" \
  --action_env="EXECAPP_HOST_TOOLCHAIN_ID=$EXECAPP_HOST_TOOLCHAIN_ID" \
  --host_action_env="PATH=$action_path" \
  --host_action_env="CC=$CC" \
  --host_action_env="CXX=$CXX" \
  --host_action_env="EXECAPP_HOST_TOOLCHAIN_ID=$EXECAPP_HOST_TOOLCHAIN_ID" \
  --test_env="PATH=$action_path" \
  --test_env="CC=$CC" \
  --test_env="CXX=$CXX" \
  --jobs=2 \
  "$@"
