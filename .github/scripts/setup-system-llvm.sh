#!/usr/bin/env bash
# Ubuntu 24.04 ships llvm-17-dev/llvm-17 in its signed universe archive:
# https://packages.ubuntu.com/noble/llvm-17-dev
set -euo pipefail
sudo apt-get update
sudo apt-get install --yes --no-install-recommends llvm-17-dev llvm-17
config=/usr/bin/llvm-config-17
version="$($config --version)"
case "$version" in
  17.*) ;;
  *) printf 'Expected LLVM 17, found %s\n' "$version" >&2; exit 1 ;;
esac
"$config" --version
"$("$config" --bindir)/llvm-tblgen" --version
printf 'EXECAPP_LLVM_CONFIG=%s\n' "$config" >> "$GITHUB_ENV"
