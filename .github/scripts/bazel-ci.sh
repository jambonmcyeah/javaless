#!/usr/bin/env bash
# setup-bazel owns the user bazelrc, Bazelisk, output base and persistent caches.
set -euo pipefail
: "${JAVA_HOME:?JDK root is required}"
: "${EXECAPP_HOST_TOOLCHAIN_ID:?Run identify-host-tools.sh first}"
: "${EXECAPP_LLVM_CONFIG:?Run setup-system-llvm.sh first}"
: "${EXECAPP_LLD_PREFIX:?Run setup-system-llvm.sh first}"
command="${1:?A Bazel command is required}"
shift
python_bin="$(dirname "$(command -v python3)")"
action_path="$python_bin:$JAVA_HOME/bin:/usr/local/bin:/usr/bin:/bin"
exec bazel \
  "$command" \
  --repo_env="EXECAPP_LLVM_CONFIG=$EXECAPP_LLVM_CONFIG" \
  --repo_env="EXECAPP_LLD_PREFIX=$EXECAPP_LLD_PREFIX" \
  --action_env="PATH=$action_path" \
  --action_env="EXECAPP_HOST_TOOLCHAIN_ID=$EXECAPP_HOST_TOOLCHAIN_ID" \
  --host_action_env="PATH=$action_path" \
  --host_action_env="EXECAPP_HOST_TOOLCHAIN_ID=$EXECAPP_HOST_TOOLCHAIN_ID" \
  --test_env="PATH=$action_path" \
  --jobs=2 \
  "$@"
