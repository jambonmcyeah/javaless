#!/usr/bin/env python3
"""Embed one declared NDK Binder link stub for the pre-exec ELF linker.

Copies the exact toolchain input. It does not manufacture an ELF stub or add a
runtime library. LLVM validates the ELF before linking. Host tests use a fake.
"""

from __future__ import annotations

import argparse
import hashlib
from pathlib import Path


def embed(source: Path, output: Path) -> None:
    data = source.read_bytes()
    if not 64 <= len(data) <= 8 * 1024 * 1024 or data[:6] != b"\x7fELF\x02\x01":
        raise ValueError("Expected a bounded ELF64 little-endian Binder link stub")
    digest = hashlib.sha256(data).hexdigest()
    rows = ["    " + ", ".join(f"0x{byte:02x}" for byte in data[start:start + 16]) + ","
            for start in range(0, len(data), 16)]
    text = (
        "// Generated from a declared Binder link stub. Do not edit.\n"
        f"// Exact input SHA-256: {digest}\n"
        '#include "backend/android17/os/bootstrap/native/ndk_link_stub.hpp"\n\n'
        "namespace backend::android17::os::detail {\nnamespace {\n"
        "alignas(16) constexpr std::uint8_t binder_stub[] = {\n"
        + "\n".join(rows)
        + "\n};\n}  // namespace\n\n"
        "std::span<const std::uint8_t> embedded_binder_link_stub() noexcept {\n"
        "    return binder_stub;\n"
        "}\n\n}  // namespace backend::android17::os::detail\n"
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(text, encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    arguments = parser.parse_args()
    embed(arguments.input, arguments.output)


if __name__ == "__main__":
    main()
