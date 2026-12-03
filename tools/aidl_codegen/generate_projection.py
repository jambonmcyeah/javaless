#!/usr/bin/env python3
"""Validate pinned semantic evidence before invoking the real AIDL generator."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import zipfile


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Duplicate manifest property: {key}")
        result[key] = value
    return result


def relative_file(value: str, root: Path = Path(".")) -> Path:
    if not isinstance(value, str):
        raise ValueError("An input path must be a string")
    path = PurePosixPath(value)
    if path.is_absolute() or not path.parts or ".." in path.parts or "\\" in value:
        raise ValueError(f"Input path must stay within its declared root: {value}")
    result = root.joinpath(*path.parts)
    if not result.is_file():
        raise ValueError(f"Declared semantic input is missing: {result}")
    return result


def verify_hash(path: Path, expected: str) -> str:
    if not isinstance(expected, str) or re.fullmatch(r"[0-9a-f]{64}", expected) is None:
        raise ValueError(f"Invalid SHA-256 identity for {path}")
    with path.open("rb") as source:
        actual = hashlib.file_digest(source, "sha256").hexdigest()
    if actual != expected:
        raise ValueError(f"SHA-256 mismatch for {path}: expected {expected}, got {actual}")
    return actual


def projection_arguments(manifest_path: Path, *, platform: str | None = None,
                         revision: str | None = None) -> list[str]:
    with manifest_path.open(encoding="utf-8") as source:
        manifest = json.load(source, object_pairs_hook=unique_object)
    if manifest.get("schema_version") != 1:
        raise ValueError("Unsupported semantic projection manifest version")
    canonical = manifest["canonical_name"]
    java_class = manifest["java_class_descriptor"]
    if not isinstance(canonical, str) or re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*(?:\.[A-Za-z_][A-Za-z_0-9]*)+", canonical) is None:
        raise ValueError("Invalid semantic canonical identity")
    if not isinstance(java_class, str) or not java_class.startswith("L") or not java_class.endswith(";"):
        raise ValueError("Invalid semantic Java class descriptor")
    framing = manifest["framing"]
    if framing not in {"device_dex", "sized_parcelable"}:
        raise ValueError("Unsupported semantic record framing")
    projection = manifest["projection"]
    semantic = relative_file(projection["path"], manifest_path.parent)
    verify_hash(semantic, projection["sha256"])
    if not isinstance(projection["revision"], str) or not projection["revision"]:
        raise ValueError("Semantic projection revision is required")

    upstream = manifest["upstream_aidl"]
    opaque = relative_file(upstream["path"])
    verify_hash(opaque, upstream["sha256"])
    if re.fullmatch(r"[0-9a-f]{40}", upstream["revision"]) is None:
        raise ValueError("Upstream AIDL needs an immutable Git revision")
    if platform is not None and platform != manifest["platform"]:
        raise ValueError("Generator platform disagrees with semantic manifest")
    if revision is not None and revision != upstream["revision"]:
        raise ValueError("Generator source revision disagrees with pinned upstream AIDL")
    content = opaque.read_bytes()
    blob = hashlib.sha1(b"blob " + str(len(content)).encode() + b"\0" + content).hexdigest()
    if blob != upstream["git_blob"]:
        raise ValueError("Upstream AIDL Git blob identity mismatch")

    # Preserve evidence without imposing one Android version's entry methods.
    # The selected generator target rejects methods its device binder does not
    # implement; a syntactically valid manifest alone cannot enable a codec.
    methods = manifest["methods"]
    if not isinstance(methods, dict) or set(methods) != {"reader", "writer"}:
        raise ValueError("Semantic manifest needs reader and writer entry identities")
    for entry in methods.values():
        if not isinstance(entry, dict) or set(entry) != {"name", "descriptor"}:
            raise ValueError("Semantic entry needs a name and descriptor")
        if not isinstance(entry["name"], str) or re.fullmatch(r"[A-Za-z_$][A-Za-z_0-9$]*", entry["name"]) is None:
            raise ValueError("Invalid semantic entry name")
        if not isinstance(entry["descriptor"], str) or not entry["descriptor"].startswith("(") or ":" in entry["descriptor"] or any(c.isspace() for c in entry["descriptor"]):
            raise ValueError("Invalid semantic entry descriptor")

    arguments = [
        "--semantic-schema", str(semantic),
        "--semantic-include", str(manifest_path.parent),
        "--semantic-revision", projection["revision"],
        "--semantic-platform", manifest["platform"],
        "--semantic-expect-java", canonical + ":" + java_class,
        "--semantic-reader", canonical + ":" + methods["reader"]["name"] + ":" + methods["reader"]["descriptor"],
        "--semantic-writer", canonical + ":" + methods["writer"]["name"] + ":" + methods["writer"]["descriptor"],
        "--semantic-evidence", str(manifest_path),
        "--semantic-evidence", str(opaque),
    ]
    fields = manifest["fields"]
    if not fields:
        raise ValueError("An explicit semantic projection cannot be empty")
    names = set()
    for field in fields:
        name = field["name"]
        descriptor = field["java_descriptor"]
        if not isinstance(name, str) or re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", name) is None or name in names:
            raise ValueError("Semantic field names must be valid and unique")
        if not isinstance(descriptor, str) or not descriptor or ":" in descriptor:
            raise ValueError("Semantic field needs a Java descriptor")
        names.add(name)
        arguments += ["--semantic-expect-field", canonical + "." + name + ":" + descriptor]
    if framing == "sized_parcelable":
        arguments += ["--sized-semantic-record", canonical]

    references = manifest["reference_inputs"]
    if not references:
        raise ValueError("Semantic projection needs pinned reference DEX evidence")
    labels = set()
    for reference in references:
        label = reference["label"]
        if not isinstance(label, str) or not label or label in labels:
            raise ValueError("Reference labels must be nonempty and unique")
        labels.add(label)
        framework = relative_file(reference["framework_path"])
        verify_hash(framework, reference["framework_sha256"])
        with zipfile.ZipFile(framework) as archive:
            entries = archive.namelist()
            if entries.count(reference["dex_entry"]) != 1:
                raise ValueError(f"Reference DEX entry is missing or ambiguous in {framework}")
            with archive.open(reference["dex_entry"]) as source:
                digest = hashlib.file_digest(source, "sha256").hexdigest()
        if digest != reference["dex_sha256"]:
            raise ValueError(f"Reference DEX identity mismatch in {framework}")
        arguments += ["--semantic-evidence", str(framework)]
    return arguments


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generator", required=True)
    parser.add_argument("--semantic-projection", type=Path, required=True)
    parser.add_argument("generator_arguments", nargs=argparse.REMAINDER)
    options = parser.parse_args()
    arguments = options.generator_arguments
    if arguments[:1] == ["--"]:
        arguments = arguments[1:]
    # The manifest is authoritative for projection selection and evidence.
    if any(value.startswith("--semantic-") or value in {"--sized-semantic-record", "--allow-external-codecs"} for value in arguments):
        parser.error("Semantic options must come from the projection manifest")
    try:
        separator = arguments.index("--") if "--" in arguments else len(arguments)
        configuration = arguments[:separator]
        required = {}
        for flag in ("--platform", "--revision"):
            positions = [index for index, value in enumerate(configuration) if value == flag]
            if len(positions) != 1 or positions[0] + 1 >= len(configuration):
                raise ValueError(f"Projection generation requires one explicit {flag}")
            required[flag] = configuration[positions[0] + 1]
        semantic = projection_arguments(options.semantic_projection,
            platform=required["--platform"], revision=required["--revision"])
        command = [options.generator, *arguments[:separator], *semantic, *arguments[separator:]]
        return subprocess.run(command, check=False).returncode
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as error:
        print(f"aidl_codegen projection: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
