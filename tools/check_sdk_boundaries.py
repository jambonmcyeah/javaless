#!/usr/bin/env python3
"""Keep the portable SDK independent of NDK and Android-version backends.

This checks literal include dependencies and known private-ABI identifiers. It
is an architecture guard, not a complete C++ parser or a substitute for review.
NDK wrappers and version-independent platform composition are checked separately.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
CPP_SUFFIXES = {".h", ".hpp", ".cpp", ".cc", ".cxx"}
# Only these concrete headers may expose native APIs; adjacent contracts remain portable.
NATIVE_BACKEND_HEADERS = {
    "backend/audio/audio.hpp",
    "backend/hardware_buffer/hardware_buffer.hpp",
    "backend/parcel/parcel.hpp",
}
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
unordered_set utility valarray variant vector version
""".split())
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)
INCLUDE_DIRECTIVE = re.compile(r"^\s*#\s*include\b[^\n]*", re.MULTILINE)
PRIVATE_NAME = re.compile(
    r"\b(?:JNIEnv|jobject|jclass|jmethodID|jfieldID|jstring|AIBinder|AParcel|"
    r"ANativeWindow|AHardwareBuffer|__ANDROID_API__|SDK_INT)\b|"
    r"\b(?:execapp|art|LIEF|llvm)::|\bplatform::android\d+\b"
)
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


def native_backend_header(path: Path, public: Path) -> bool:
    return within(path, public) and path.relative_to(public).as_posix() in NATIVE_BACKEND_HEADERS


def check(root: Path) -> list[str]:
    root = root.resolve()
    public = root / "include/javaless"
    core = root / "src/sdk"
    ndk_source = root / "src/platform/ndk"
    common_source = root / "src/platform/common"
    obsolete_header_roots = (public / "ndk", public / "backend/ndk")
    errors: list[str] = []
    for old in ("src/bootstrap", "src/common", "src/runtime", "protocol"):
        if (root / old).exists():
            errors.append(f"{old}: Android-specific implementation belongs under src/platform/android17")
    for directory in (public, core, ndk_source, common_source):
        for path in sorted(directory.rglob("*")) if directory.exists() else []:
            if path.suffix not in CPP_SUFFIXES or not path.is_file():
                continue
            ndk_layer = native_backend_header(path, public) or within(path, ndk_source)
            common_layer = within(path, common_source)
            contents = uncomment(path.read_text(encoding="utf-8"))
            relative = path.relative_to(root).as_posix()
            if any(within(path, old) for old in obsolete_header_roots):
                errors.append(f"{relative}: backend headers belong in component directories under include/javaless/backend")

            def error(offset: int, message: str) -> None:
                line = contents.count("\n", 0, offset) + 1
                errors.append(f"{relative}:{line}: {message}")

            for directive in INCLUDE_DIRECTIVE.finditer(contents):
                if not INCLUDE.fullmatch(directive.group()) and not (
                    relative == "include/javaless/backend/selected.hpp" and
                    directive.group().strip() == "#include JAVALESS_BACKEND_CONFIG"
                ):
                    error(directive.start(), "use literal includes so dependency boundaries can be checked")
            for include in INCLUDE.finditer(contents):
                delimiter, name = include.groups()
                if name.startswith(("javaless/ndk/", "javaless/backend/ndk/")):
                    error(include.start(), f"obsolete NDK header path {name!r}; use its backend component directory")
                    continue
                if delimiter == "<" and name in STANDARD_HEADERS:
                    continue
                if ndk_layer and delimiter == "<" and (
                    name.startswith(("android/", "aaudio/", "EGL/", "GLES", "vulkan/", "sys/"))
                    or name in {"jni.h", "unistd.h", "fcntl.h", "poll.h", "dlfcn.h", "errno.h"}
                ):
                    continue
                candidates = [root / "include" / name, path.parent / name]
                resolved = next((p.resolve() for p in candidates if p.is_file()), None)
                allowed_roots = [public] + ([] if within(path, public) else [core])
                if ndk_layer:
                    allowed_roots.append(ndk_source)
                if ndk_layer or common_layer:
                    allowed_roots.append(common_source)
                valid = resolved is not None and any(within(resolved, p) for p in allowed_roots)
                if resolved is not None and any(within(resolved, old) for old in obsolete_header_roots):
                    valid = False
                if not (ndk_layer or common_layer) and resolved is not None and native_backend_header(resolved, public):
                    valid = False
                if not valid:
                    error(include.start(), f"include {name!r} crosses the portable/NDK/backend boundary")
            if not ndk_layer:
                for match in PRIVATE_NAME.finditer(contents):
                    error(match.start(), f"private platform identifier {match.group()!r} belongs in a platform layer")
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
