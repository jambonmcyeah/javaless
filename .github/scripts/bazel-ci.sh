#!/usr/bin/env bash
# Keep all CI Bazel invocations on the same download and action caches.
set -euo pipefail
: "${RUNNER_TEMP:?Temporary directory is required}"
: "${JAVA_HOME:?JDK root is required}"
: "${EXECAPP_HOST_TOOLCHAIN_ID:?Run setup-bazel.sh first}"
: "${EXECAPP_LLVM_CONFIG:?Run setup-system-llvm.sh first}"
command="${1:?A Bazel command is required}"
shift
python_bin="$(dirname "$(command -v python3)")"
action_path="$python_bin:$JAVA_HOME/bin:/usr/local/bin:/usr/bin:/bin"
exec "$RUNNER_TEMP/execapp-bazel/bin/bazel" \
  --output_user_root="$RUNNER_TEMP/execapp-bazel-output" \
  "$command" \
  --repository_cache="$RUNNER_TEMP/bazel-cache/repository" \
  --disk_cache="$RUNNER_TEMP/bazel-cache/actions" \
  --repo_env="EXECAPP_LLVM_CONFIG=$EXECAPP_LLVM_CONFIG" \
  --action_env="PATH=$action_path" \
  --action_env="EXECAPP_HOST_TOOLCHAIN_ID=$EXECAPP_HOST_TOOLCHAIN_ID" \
  --host_action_env="PATH=$action_path" \
  --host_action_env="EXECAPP_HOST_TOOLCHAIN_ID=$EXECAPP_HOST_TOOLCHAIN_ID" \
  --test_env="PATH=$action_path" \
  --jobs=2 \
  "$@"
