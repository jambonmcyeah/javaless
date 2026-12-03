#!/usr/bin/env python3
"""Verify and generate the deliberately small Android 17 Binder protocol subset.

The checked-in lock was derived from AOSP android-17.0.0_r1, not guessed from
transaction numbers on another Android release.  All generated method IDs are
zero-based AIDL IDs.  C++ callback constants include FIRST_CALL_TRANSACTION (1).
This is a small declaration parser, not a replacement for the AIDL compiler;
the generated files are compiled by the SDK's actual NDK AIDL backend.
"""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import json
import pathlib
import re
import sys


ROOT = pathlib.Path(__file__).resolve().parents[1]
DEFAULT_LOCK = ROOT / "src/backend/android17/os/protocol/android17-lock.json"


@dataclasses.dataclass(frozen=True)
class Method:
    name: str
    aidl_id: int
    oneway: bool
    declaration: str


@dataclasses.dataclass(frozen=True)
class Interface:
    package: str
    name: str
    methods: tuple[Method, ...]

    @property
    def descriptor(self) -> str:
        return f"{self.package}.{self.name}"


def git_blob_hash(data: bytes) -> str:
    return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()


def strip_comments(source: str) -> str:
    # Strings are matched first so annotation strings containing // survive.
    token = re.compile(r'"(?:\\.|[^"\\])*"|/\*.*?\*/|//[^\n]*', re.S)
    return token.sub(lambda m: m.group() if m.group().startswith('"') else " ", source)


def strip_annotations(source: str) -> str:
    result: list[str] = []
    pos = 0
    while pos < len(source):
        if source[pos] != "@":
            result.append(source[pos])
            pos += 1
            continue
        match = re.match(r"@[A-Za-z_][\w.]*", source[pos:])
        if not match:
            raise ValueError("Malformed AIDL annotation")
        pos += len(match.group())
        while pos < len(source) and source[pos].isspace():
            pos += 1
        if pos < len(source) and source[pos] == "(":
            depth = 0
            in_string = False
            escaped = False
            while pos < len(source):
                char = source[pos]
                pos += 1
                if in_string:
                    if escaped:
                        escaped = False
                    elif char == "\\":
                        escaped = True
                    elif char == '"':
                        in_string = False
                    continue
                if char == '"':
                    in_string = True
                elif char == "(":
                    depth += 1
                elif char == ")":
                    depth -= 1
                    if depth == 0:
                        break
            if depth or in_string:
                raise ValueError("Unterminated AIDL annotation")
        result.append(" ")
    return "".join(result)


def parse_aidl(source: str) -> Interface:
    text = strip_annotations(strip_comments(source))
    package = re.search(r"\bpackage\s+([\w.]+)\s*;", text)
    interface = re.search(r"\b(?:(oneway)\s+)?interface\s+(\w+)\s*\{", text)
    if not package or not interface:
        raise ValueError("Expected exactly one packaged AIDL interface")
    start = interface.end()
    end = text.find("}", start)
    if end < 0 or "{" in text[start:end]:
        raise ValueError("Unsupported nested or unterminated AIDL interface")
    body = text[start:end]
    methods: list[Method] = []
    explicit_ids: list[bool] = []
    for statement in body.split(";"):
        statement = " ".join(statement.split())
        if not statement or statement.startswith("const "):
            continue
        declaration = re.fullmatch(
            r"(?:(oneway)\s+)?([\w.<>,\[\]? ]+)\s+(\w+)\s*\((.*)\)"
            r"\s*(?:=\s*(\d+))?",
            statement,
        )
        if not declaration:
            raise ValueError(f"Unsupported AIDL declaration: {statement[:120]}")
        manual = declaration.group(5)
        explicit_ids.append(manual is not None)
        aidl_id = int(manual) if manual is not None else len(methods)
        methods.append(Method(declaration.group(3), aidl_id,
                              bool(interface.group(1) or declaration.group(1)),
                              statement))
    if any(explicit_ids) and not all(explicit_ids):
        raise ValueError("AIDL cannot mix explicit and implicit method IDs")
    names = [method.name for method in methods]
    ids = [method.aidl_id for method in methods]
    if len(set(names)) != len(names) or len(set(ids)) != len(ids):
        raise ValueError("Duplicate AIDL method name or ID")
    if any(code < 0 or code > 0xFFFFFE for code in ids):
        raise ValueError("AIDL transaction ID is outside the Binder user range")
    return Interface(package.group(1), interface.group(2), tuple(methods))


def source_path(aosp: pathlib.Path | None, entry: dict) -> pathlib.Path:
    if aosp is None:
        return ROOT / "src/backend/android17/os/protocol" / entry["snapshot"]
    framework = aosp / "frameworks/base"
    return (framework if framework.is_dir() else aosp) / entry["path"]


def verify_sources(lock: dict, aosp: pathlib.Path | None = None) -> dict[str, Interface]:
    interfaces: dict[str, Interface] = {}
    for descriptor, entry in lock["interfaces"].items():
        path = source_path(aosp, entry)
        data = path.read_bytes()
        actual_blob = git_blob_hash(data)
        if actual_blob != entry["git_blob_sha1"]:
            raise ValueError(f"{path}: source drift: expected blob {entry['git_blob_sha1']}, "
                             f"got {actual_blob}; this POC does not silently accept another build")
        parsed = parse_aidl(data.decode("utf-8"))
        if parsed.descriptor != descriptor:
            raise ValueError(f"{path}: unexpected interface {parsed.descriptor}")
        actual = {method.name: method for method in parsed.methods}
        for name, expected in entry["methods"].items():
            if name not in actual or actual[name].aidl_id != expected["aidl_id"]:
                raise ValueError(f"{descriptor}.{name}: transaction ID does not match lock")
            if actual[name].oneway != expected["oneway"]:
                raise ValueError(f"{descriptor}.{name}: oneway flag does not match lock")
        interfaces[descriptor] = parsed
    for entry in lock.get("wire_sources", []):
        path = source_path(aosp, entry)
        if git_blob_hash(path.read_bytes()) != entry["git_blob_sha1"]:
            raise ValueError(f"{path}: Parcelable schema source does not match the Android 17 lock")
    return interfaces


def capitalized(name: str) -> str:
    return name[0].upper() + name[1:]


def generate(lock: dict, out: pathlib.Path) -> list[pathlib.Path]:
    out.mkdir(parents=True, exist_ok=True)
    written: list[pathlib.Path] = []
    header = ["// Generated by tools/generate_protocol.py; do not edit.",
              "#pragma once", "#include <cstdint>", "", "namespace backend::android17::os::detail::protocol {",
              f'inline constexpr char kFrameworkTag[] = "{lock["tag"]}";',
              "inline constexpr std::uint32_t kFirstCallTransaction = 1;", ""]
    for descriptor, entry in lock["interfaces"].items():
        package, name = descriptor.rsplit(".", 1)
        short = name[1:] if name.startswith("I") else name
        header.append(f'inline constexpr char k{short}Descriptor[] = "{descriptor}";')
        for method, metadata in entry["methods"].items():
            header.append(f"inline constexpr std::uint32_t k{short}{capitalized(method)} = "
                          f"kFirstCallTransaction + {metadata['aidl_id']};")
        header.append("")
        thin_methods = entry.get("thin_methods", [])
        if not thin_methods:
            continue
        lines = ["// Generated by tools/generate_protocol.py; do not edit.",
                 f"// Wire subset of AOSP {lock['tag']}; descriptor and method IDs are original.",
                 "// Null-suffixed methods accept ZERO ONLY in *Absent slots.",
                 "// These slots are the original nullable Parcelable/CharSequence presence markers.",
                 f"package {package};", "", f"interface {name} {{"]
        for thin in thin_methods:
            metadata = entry["methods"][thin["source_method"]]
            lines.append(f"    // Original method: {thin['source_method']}.")
            lines.append(f"    {thin['declaration']} = {metadata['aidl_id']};")
        lines.extend(["}", ""])
        path = out / pathlib.Path(*package.split(".")) / f"{name}.aidl"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("\n".join(lines), encoding="utf-8")
        written.append(path)
    app = lock["interfaces"].get("android.app.IApplicationThread")
    if app:
        header.append("inline const char* applicationThreadMethodName(std::uint32_t code) {")
        header.append("    switch (code) {")
        for method in app["methods"]:
            header.append(f'    case kApplicationThread{capitalized(method)}: return "{method}";')
        header.extend(['    default: return "unknown";', "    }", "}"])
    header.extend(["}  // namespace backend::android17::os::detail::protocol", ""])
    path = out / "protocol_ids.h"
    path.write_text("\n".join(header), encoding="utf-8")
    written.append(path)
    return written


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lock", type=pathlib.Path, default=DEFAULT_LOCK)
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "src/backend/android17/os/protocol")
    parser.add_argument("--aosp", type=pathlib.Path,
                        help="AOSP tree or frameworks/base root; verify exact pinned source blobs")
    parser.add_argument("--from-lock", action="store_true",
                        help="Use reviewed lock after verifying bundled upstream snapshots (default)")
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args(argv)
    if args.aosp and args.from_lock:
        parser.error("--aosp and --from-lock are mutually exclusive")
    try:
        lock = json.loads(args.lock.read_text(encoding="utf-8"))
        verify_sources(lock, args.aosp)
        if not args.verify_only:
            for path in generate(lock, args.out):
                print(path)
        print(f"Verified {lock['tag']}: {len(lock['interfaces'])} interfaces", file=sys.stderr)
    except (OSError, ValueError, KeyError, json.JSONDecodeError) as error:
        print(f"protocol: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
