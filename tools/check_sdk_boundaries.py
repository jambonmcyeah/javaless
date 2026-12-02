#!/usr/bin/env python3
"""Check frontend, backend and explicit integration dependencies.

This existing architecture guard checks includes and recognizable domain names.
It is not a C++ parser, a compiler, an ABI audit, or a replacement for the actual
backend concepts and target-wide build selection. It adds no policy framework.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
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
unordered_set utility valarray variant vector version
""".split())
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"\n]+)[>"][ \t]*$', re.MULTILINE)
INCLUDE_DIRECTIVE = re.compile(r"^[ \t]*#[ \t]*include\b[^\n]*", re.MULTILINE)
SELECTED_INCLUDE = re.compile(r"^[ \t]*#[ \t]*include[ \t]+JAVALESS_BACKEND_CONFIG[ \t]*$")
PRIVATE_NAME = re.compile(
    r"\b(?:JNIEnv|jobject|jclass|jmethodID|jfieldID|jstring|AIBinder|AParcel|"
    r"ANativeWindow|AHardwareBuffer|__ANDROID_API__|SDK_INT)\b|"
    r"\b(?:execapp|art|LIEF|llvm)::|\bplatform::android\d+\b|"
    r"\b(?:jl::)?backend::(?:ndk|jni|android\d+)\b|"
    r"(?<![\w:])(?:ndk|jni|android\d+)::"
)
FRONTEND_NAME = re.compile(
    r"\bjl::(?:app|content|graphics|os|view)(?=::|\s*\{)|"
    r"(?<![\w:])(?:app|content|graphics|os|view)::|"
    r"\bjl::(?:Error|ErrorCode|Status)\b|\bsemantic::FrontendDomain\b"
)
# This is a vendored AOSP facade, not a public SDK frontend header. Its source
# and include-root declarations are checked by the AOSP dependency package.
VENDORED_HEADERS = {"javaless/aosp_dex.h"}
OWNER_HEADER = "include/javaless/backend/ndk/hardware_buffer.hpp"
OWNER_CLASSES = r"(?:HardwareBuffer|SyncFence)"
OWNER_TEMPLATE = r"template\s*<\s*(?:jl::)?backend::HardwareBufferProvider(?:\s+\w+)?\s*>"
OWNER_DECLARATION = re.compile(OWNER_TEMPLATE + r"\s*class\s+" + OWNER_CLASSES + r"\s*;")
OWNER_NAMESPACE = re.compile(r"\bnamespace\s+jl::graphics\s*\{([^{}]*)\}", re.DOTALL)
OWNER_FRIEND = re.compile(OWNER_TEMPLATE + r"\s*friend\s+class\s+(?:jl::)?graphics::" + OWNER_CLASSES + r"\s*;")


def blank(text: str) -> str:
    return "".join("\n" if character == "\n" else " " for character in text)


def uncomment(text: str) -> str:
    # Preserve source lines; strings are retained for include scanning.
    token = re.compile(r""""(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|/\*.*?\*/|//[^\n]*""", re.DOTALL)
    return token.sub(lambda match: blank(match.group()) if match.group().startswith(("/*", "//"))
                     else match.group(), text)


def code_names(text: str) -> str:
    return re.sub(r""""(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'""",
                  lambda match: blank(match.group()), text)


def within(path: Path, root: Path) -> bool:
    return path == root or root in path.parents


def layer(path: Path, root: Path) -> tuple[str, str | None]:
    try:
        parts = path.relative_to(root).parts
    except ValueError:
        return "external", None
    if parts[:2] == ("include", "javaless"):
        tail = parts[2:]
        if tail[:1] == ("core",):
            return ("frontend", None) if tail == ("core", "error.hpp") else ("neutral", None)
        if tail[:1] == ("backend",):
            if len(tail) == 2:
                return ("selection", None) if tail[1] == "selected.hpp" else ("contract", None)
            return "backend", tail[1]
        if tail[:1] == ("integration",):
            return "integration", None
        if tail[:1] == ("ndk",):
            return "legacy", "ndk"
        return "frontend", None
    if parts[:2] in (("src", "sdk"), ("src", "frontends")):
        return "frontend", None
    if parts[:2] == ("src", "platform") and len(parts) >= 3:
        return "backend", parts[2]
    if parts[:2] == ("src", "integration"):
        return "integration", parts[2] if len(parts) >= 3 else None
    return "external", None


def dependency(root: Path, source: Path, name: str) -> Path | None:
    candidates = [source.parent / name, root / "include" / name, root / "src" / name]
    _, component = layer(source, root)
    if component:
        candidates.append(root / "src/platform" / component / name)
    found = next((candidate.resolve() for candidate in candidates if candidate.is_file()), None)
    if found is not None:
        return found
    # Recognize prohibited project dependencies even when a header is missing.
    if name.startswith("javaless/"):
        return (root / "include" / name).resolve()
    if name.startswith("integration/"):
        return (root / "src" / name).resolve()
    if name.startswith(("./", "../")) or Path(name).is_absolute():
        return (source.parent / name).resolve()
    return None


def allowed(source: tuple[str, str | None], target: tuple[str, str | None]) -> bool:
    origin, component = source
    destination, target_component = target
    if destination == "legacy":
        return False
    if origin == "integration":
        return destination != "external"
    if origin == "neutral":
        return destination == "neutral"
    if origin in {"contract", "selection"}:
        return destination in {"neutral", "contract"}
    if origin == "frontend":
        return destination in {"neutral", "contract", "selection", "frontend"}
    if origin == "backend":
        if destination in {"neutral", "contract"}:
            return True
        if destination != "backend":
            return False
        # Version-independent components cannot reach into a version backend;
        # versioned components may use shared components and their own version.
        target_version = bool(target_component and re.fullmatch(r"android\d+", target_component))
        return not target_version or component == target_component
    return False


def without_owner_declarations(text: str) -> str:
    def declaration_block(match: re.Match[str]) -> str:
        remaining = OWNER_DECLARATION.sub("", match.group(1))
        return blank(match.group()) if not remaining.strip() else match.group()
    text = OWNER_NAMESPACE.sub(declaration_block, text)
    return OWNER_FRIEND.sub(lambda match: blank(match.group()), text)


def check(root: Path) -> list[str]:
    root = root.resolve()
    errors: list[str] = []
    for old in ("src/bootstrap", "src/common", "src/runtime", "protocol"):
        if any(path.is_file() for path in (root / old).rglob("*")):
            errors.append(f"{old}: Android-specific implementation belongs under src/platform/android17")
    if any(path.is_file() for path in (root / "include/javaless/ndk").rglob("*")):
        errors.append("include/javaless/ndk: NDK adapters belong under include/javaless/backend/ndk")
    roots = ("include/javaless", "src/sdk", "src/frontends", "src/platform", "src/integration")
    paths = sorted({path for directory in roots for path in (root / directory).rglob("*")
                    if path.is_file() and path.suffix in CPP_SUFFIXES})
    for path in paths:
        # Source snapshots are upstream evidence, not project implementation.
        parts = path.relative_to(root).parts
        if len(parts) > 4 and parts[:2] == ("src", "platform") and parts[3] == "protocol" and (
            parts[4] == "source" or parts[4].endswith("-sources")
        ):
            continue
        source = layer(path, root)
        contents = uncomment(path.read_text(encoding="utf-8"))
        relative = path.relative_to(root).as_posix()

        def error(offset: int, message: str) -> None:
            line = contents.count("\n", 0, offset) + 1
            errors.append(f"{relative}:{line}: {message}")

        for directive in INCLUDE_DIRECTIVE.finditer(contents):
            if INCLUDE.fullmatch(directive.group()):
                continue
            if relative == "include/javaless/backend/selected.hpp" and SELECTED_INCLUDE.fullmatch(directive.group()):
                continue
            error(directive.start(), "use literal includes; only backend/selected.hpp may include JAVALESS_BACKEND_CONFIG")
        for include in INCLUDE.finditer(contents):
            delimiter, name = include.groups()
            if delimiter == "<" and name in STANDARD_HEADERS:
                continue
            if source[0] in {"backend", "integration"} and name in VENDORED_HEADERS:
                continue
            resolved = dependency(root, path, name)
            target = layer(resolved, root) if resolved is not None else ("external", None)
            if target[0] == "external" and source[0] in {"backend", "integration"}:
                # Platform/vendor/generated header availability belongs to the
                # selected compiler toolchain and declared build dependencies.
                continue
            if resolved is None or not resolved.is_file() or not allowed(source, target):
                error(include.start(), f"include {name!r} crosses the {source[0]}/{target[0]} boundary")
        names = code_names(contents)
        if source[0] in {"frontend", "neutral", "contract", "selection"}:
            for match in PRIVATE_NAME.finditer(names):
                error(match.start(), f"concrete platform identifier {match.group()!r} belongs in a backend or integration")
        if source[0] == "backend":
            if relative == OWNER_HEADER:
                names = without_owner_declarations(names)
            for match in FRONTEND_NAME.finditer(names):
                error(match.start(), f"frontend domain {match.group()!r} belongs in explicit integration")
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
    print("SDK boundaries: frontend, neutral contracts, backend components and explicit integration are separated")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
