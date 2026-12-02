#!/usr/bin/env bash
# Ubuntu 24.04 ships LLVM/LLD 17 in its signed universe archive:
# https://packages.ubuntu.com/noble/llvm-17-dev
# https://packages.ubuntu.com/noble/liblld-17-dev
set -euo pipefail
sudo apt-get update
sudo apt-get install --yes --no-install-recommends \
  llvm-17-dev llvm-17 liblld-17-dev zlib1g-dev libzstd-dev
config=/usr/bin/llvm-config-17
version="$($config --version)"
case "$version" in
  17.*) ;;
  *) printf 'Expected LLVM 17, found %s\n' "$version" >&2; exit 1 ;;
esac
"$config" --version
"$("$config" --bindir)/llvm-tblgen" --version
printf 'EXECAPP_LLVM_CONFIG=%s\n' "$config" >> "$GITHUB_ENV"
printf 'EXECAPP_LLD_PREFIX=%s\n' "$("$config" --prefix)" >> "$GITHUB_ENV"
