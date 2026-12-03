#!/usr/bin/env python3
"""Keep the portable SDK independent of NDK and Android-version backends.

This checks literal include dependencies and known private-ABI identifiers. It
is an architecture guard, not a complete C++ parser or a substitute for review.
NDK wrappers and version-independent platform composition are checked separately.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import sys


# Retain Bazel's declared runfiles tree instead of selecting the checkout.
ROOT = Path(__file__).absolute().parents[1]
CPP_SUFFIXES = {".h", ".hpp", ".cpp", ".cc", ".cxx"}
STANDARD_HEADERS = set("""
algorithm any array atomic barrier bit bitset cassert cctype cerrno cfenv cfloat
charconv chrono cinttypes climits clocale cmath codecvt compare complex concepts
condition_variable coroutine csetjmp csignal cstdarg cstddef cstdint cstdio
cstdlib cstring ctime cuchar cwchar cwctype deque exception execution expected
filesystem flat_map flat_set format forward_list fstream functional future
generator initializer_list iomanip ios iosfwd iostream istream iterator latch
limits list locale map mdspan memory memory_resource mutex new numbers numeric
optional ostream print queue random ranges ratio regex scoped_allocator
semaphore set shared_mutex source_location span spanstream sstream stack
stacktrace stdexcept stdfloat stop_token streambuf string string_view strstream
syncstream system_error thread tuple type_traits typeindex typeinfo unordered_map
unordered_set utility valarray variant vector version stddef.h stdint.h
""".split())
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)
INCLUDE_DIRECTIVE = re.compile(r"^\s*#\s*include\b[^\n]*", re.MULTILINE)
PRIVATE_NAME = re.compile(
    r"\b(?:JNIEnv|jobject|jclass|jmethodID|jfieldID|jstring|AIBinder|AParcel|"
    r"ANativeWindow|AHardwareBuffer|AAudioStream|AAudioStreamBuilder|__ANDROID_API__|SDK_INT)\b|"
    r"\bLIEF::|\bbackend::android\d+::"
)
COMPILER_NAME = re.compile(r"\b(?:art|llvm|lld)::")
NDK_OPERATION = re.compile(
    r"\b(?:AParcel|AIBinder|ANativeWindow|AHardwareBuffer|AAudio[A-Za-z0-9]*)_"
    r"[A-Za-z0-9_]+\b"
)


def uncomment(text: str) -> str:
    # Preserve newlines so diagnostics keep their original source positions.
    return re.sub(r'/\*.*?\*/|//[^\n]*',
                  lambda match: "\n" * match.group().count("\n"), text, flags=re.DOTALL)


def within(path: Path, root: Path) -> bool:
    return path == root or root in path.parents


def check(root: Path) -> list[str]:
    root = root.resolve()
    # Runfiles directories are real, but their leaf files point into the
    # checkout. Only the checker's own runfiles tree has that backing root;
    # an explicitly supplied fixture remains confined to its own source tree.
    backing_root = Path(__file__).resolve().parents[1] if root == ROOT.resolve() else root
    public = root / "include"
    core = public / "core"
    contracts = public / "backend/contracts"
    sdk = public / "sdk"
    selected = public / "backend/selected.hpp"
    ndk = public / "backend/ndk"
    android17 = public / "backend/android17"
    sdk_source = root / "src/sdk"
    ndk_source = root / "src/backend/ndk"
    common_source = root / "src/backend/common"
    common_bootstrap = common_source / "os/bootstrap"
    android17_source = root / "src/backend/android17"
    errors: list[str] = []
    for old in ("include/javaless", "src/platform", "src/bootstrap", "src/common", "src/runtime", "protocol"):
        if (root / old).exists():
            errors.append(f"{old}: use include/core, include/backend, include/sdk and src/backend subsystem paths")
    for directory in (public, sdk_source, ndk_source, common_source):
        for path in sorted(directory.rglob("*")) if directory.exists() else []:
            if path.suffix not in CPP_SUFFIXES or not path.is_file():
                continue
            ndk_layer = within(path, ndk) or within(path, ndk_source)
            version_layer = within(path, android17)
            common_layer = within(path, common_source)
            bootstrap_layer = within(path, common_bootstrap)
            sdk_layer = within(path, sdk) or within(path, sdk_source)
            contents = uncomment(path.read_text(encoding="utf-8"))
            relative = path.relative_to(root).as_posix()

            def error(offset: int, message: str) -> None:
                line = contents.count("\n", 0, offset) + 1
                errors.append(f"{relative}:{line}: {message}")

            for directive in INCLUDE_DIRECTIVE.finditer(contents):
                if not INCLUDE.fullmatch(directive.group()) and not (
                    path == selected and
                    directive.group().strip() == "#include JAVALESS_BACKEND_CONFIG"
                ):
                    error(directive.start(), "use literal includes so dependency boundaries can be checked")
            for include in INCLUDE.finditer(contents):
                delimiter, name = include.groups()
                if name.startswith("javaless/"):
                    error(include.start(), "obsolete public include prefix; use core/, backend/ or sdk/")
                    continue
                if delimiter == "<" and name in STANDARD_HEADERS:
                    continue
                if bootstrap_layer and delimiter == "<" and name.startswith(("llvm/", "lld/", "dex/", "aosp_dex/")):
                    continue
                if (ndk_layer or version_layer) and delimiter == "<" and (
                    name.startswith(("android/", "aaudio/", "EGL/", "GLES", "vulkan/", "sys/"))
                    or name in {"jni.h", "unistd.h", "fcntl.h", "poll.h", "dlfcn.h", "errno.h", "elf.h", "linux/memfd.h"}
                ):
                    continue
                candidates = [public / name, root / "src" / name, path.parent / name]
                candidate = next((p for p in candidates if p.is_file()), None)
                allowed_roots = [core]
                if not within(path, core):
                    allowed_roots.append(contracts)
                if sdk_layer:
                    allowed_roots += [sdk, selected]
                if within(path, sdk_source):
                    allowed_roots.append(sdk_source)
                if ndk_layer or common_layer or version_layer:
                    allowed_roots.append(ndk)
                if ndk_layer:
                    allowed_roots.append(ndk_source)
                if ndk_layer or common_layer:
                    allowed_roots.append(common_source)
                if version_layer:
                    allowed_roots += [android17, android17_source]
                # Check both the declared path and its physical target. This
                # accepts ordinary runfiles links without letting a portable
                # alias conceal a native/private header or an escaping path.
                valid = candidate is not None and any(
                    within(Path(os.path.abspath(candidate)), allowed) and
                    within(candidate.resolve(), backing_root / allowed.relative_to(root))
                    for allowed in allowed_roots
                )
                # Compiler metadata must not reach reusable runtime wrappers
                # indirectly through an otherwise permitted common header.
                if valid and not bootstrap_layer and (
                    within(Path(os.path.abspath(candidate)), common_bootstrap) or
                    within(candidate.resolve(), backing_root / common_bootstrap.relative_to(root))
                ):
                    valid = False
                if not valid:
                    error(include.start(), f"include {name!r} crosses the core/contract/SDK/backend boundary")
            if not (ndk_layer or version_layer):
                for match in PRIVATE_NAME.finditer(contents):
                    error(match.start(), f"private platform identifier {match.group()!r} belongs in a platform layer")
            if not bootstrap_layer:
                for match in COMPILER_NAME.finditer(contents):
                    error(match.start(), f"compiler identifier {match.group()!r} belongs in bootstrap")
            if common_layer:
                for match in NDK_OPERATION.finditer(contents):
                    error(match.start(), f"native NDK operation {match.group()!r} belongs in the NDK implementation")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    args = parser.parse_args()
    errors = check(args.root)
    for error in errors:
        print(error, file=sys.stderr)
    if errors:
        return 1
    print("SDK boundaries: portable SDK, shared platform composition and native wrappers are separated from version backends")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
