"""Shared APK container and ELF audits; no compiler or SDK discovery occurs here."""

from __future__ import annotations

import hashlib
from pathlib import Path
import re
import shlex
import struct
import subprocess
import zipfile


def run(argv: list[str | Path], *, env: dict[str, str], capture: bool = False,
        display_output: bool = True) -> str:
    command = [str(arg) for arg in argv]
    print("+ " + shlex.join(command), flush=True)
    result = subprocess.run(command, env=env, text=True, check=True,
                            stdout=subprocess.PIPE if capture else None,
                            stderr=subprocess.STDOUT if capture else None)
    if capture and result.stdout and display_output:
        print(result.stdout, end="" if result.stdout.endswith("\n") else "\n", flush=True)
    return result.stdout or ""


def add_zip_file(archive: zipfile.ZipFile, path: Path, name: str, executable: bool = False) -> None:
    info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
    info.create_system = 3
    info.external_attr = ((0o100755 if executable else 0o100644) << 16)
    info.compress_type = zipfile.ZIP_DEFLATED
    archive.writestr(info, path.read_bytes())


def verify_elf(path: Path, executable: bool, abi: str = "arm64-v8a") -> dict:
    """Check the built bytes, including every PT_LOAD's 16 KiB alignment."""
    data = path.read_bytes()
    if len(data) < 64 or data[:6] != b"\x7fELF\x02\x01":
        raise ValueError(f"Expected a little-endian ELF64 file: {path}")
    fields = struct.unpack_from("<16sHHIQQQIHHHHHH", data)
    elf_type, machine, phoff, phsize, phcount = fields[1], fields[2], fields[5], fields[9], fields[10]
    expected_machine, machine_name = {"arm64-v8a": (183, "AArch64"), "x86_64": (62, "x86-64")}[abi]
    if elf_type != 3 or machine != expected_machine:
        raise ValueError(f"Expected a {machine_name} ET_DYN image: {path}")
    if phsize != 56 or phoff + phsize * phcount > len(data):
        raise ValueError(f"Invalid ELF program header table: {path}")
    interpreter = None
    load_alignments = []
    for index in range(phcount):
        kind, _, offset, _, _, size, _, alignment = struct.unpack_from("<IIQQQQQQ", data, phoff + index * phsize)
        if kind == 1:
            if alignment < 16384 or alignment & (alignment - 1):
                raise ValueError(f"ELF PT_LOAD is not aligned for 16 KiB pages: {path}")
            load_alignments.append(alignment)
        if kind == 3:
            if offset + size > len(data):
                raise ValueError(f"Invalid ELF interpreter segment: {path}")
            interpreter = data[offset:offset + size].rstrip(b"\0").decode("ascii")
    if not load_alignments or bool(interpreter) != executable:
        raise ValueError(f"Unexpected executable/DSO ELF program headers: {path}")
    if executable and interpreter != "/system/bin/linker64":
        raise ValueError(f"Unexpected Android executable interpreter: {interpreter}")
    return {
        "file": path.name, "elf_class": "ELF64", "machine": machine_name, "type": "ET_DYN",
        "interpreter": interpreter, "load_segment_alignments": load_alignments,
        "sha256": hashlib.sha256(data).hexdigest(),
    }


def verify_runtime_engine(path: Path, tools: dict, env: dict, *, runner=run) -> dict:
    """Audit the actual unstripped replacement executable, including local symbols."""
    dynamic = runner([tools["readelf"], "--dynamic", "--wide", path], env=env, capture=True)
    dependencies = re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", dynamic)
    forbidden_libraries = [name for name in dependencies
                           if re.search(r"llvm|lld|dexfile|libart|lief|wasm|wamr|wasmtime|wasmer|cranelift", name, re.I)]
    if forbidden_libraries:
        raise ValueError("Post-exec runtime depends on compiler/VM libraries: " + ", ".join(forbidden_libraries))
    non_ndk_binder = [name for name in dependencies
                     if re.fullmatch(r"lib(?:binder|utils|base|binder_rpc|binder_services)(?:\.so(?:\..*)?)", name)]
    if non_ndk_binder:
        raise ValueError("Post-exec executable directly links non-NDK Binder/support libraries: " +
                         ", ".join(non_ndk_binder))
    symbols = runner([tools["readelf"], "--symbols", "--demangle", "--wide", path], env=env,
                  capture=True, display_output=False)
    if ".symtab" not in symbols:
        raise ValueError("Post-exec audit requires the full unstripped symbol table")
    forbidden = re.compile(r"(?:\b(?:llvm|LLVM|lld|art|LIEF|aosp_dex)::|\bLLVM[A-Z_][A-Za-z_0-9]*|\blief_|"
                           r"\b(?:wasm_runtime_|wasmtime_|wasmer_|m3_))|"
                           r"\bbackend::android17::os::detail::(?:DexCatalog::|parcel_program::RunProgram|CompileNativeParcel|"
                           r"(?:link|validate)_native_parcel_elf|embedded_binder_link_stub|"
                           r"(?:[A-Za-z_][A-Za-z_0-9]*::)*CompileNativeParcel(?:Layouts)?)\b|"
                           r"\bbackend::common::os::detail::(?:DexCatalog::|DecodedDexInstructions::|DecodeError::|"
                           r"bind_codec_record(?:_with_target)?|validate_codec_record_plan(?:_with_target)?)\b")
    matches = [line.strip() for line in symbols.splitlines() if forbidden.search(line)]
    if matches:
        raise ValueError("Post-exec runtime contains compiler/VM/interpreter symbols: " + "; ".join(matches[:8]))
    vendored_binder = re.compile(
        r"\bandroid::(?:Parcel|IBinder|BBinder|BpBinder|IPCThreadState|ProcessState|RefBase|"
        r"String8|String16|VectorImpl|SharedBuffer|RpcSession|RpcServer|RpcState|RpcTransport\w*)\b|"
        r"\bandroid::base::|\baosp_binder::|"
        r"\bbackend::android17::os::detail::(?:OwnedParcelReader|ParcelMemoryReader)::")
    binder_matches = [line.strip() for line in symbols.splitlines() if vendored_binder.search(line)]
    if binder_matches:
        raise ValueError("Post-exec runtime contains vendored Binder/support or owned-reader symbols: " +
                         "; ".join(binder_matches[:8]))
    return {"engine": "native-aot", "checked_binary": path.name,
            "checked_full_symbol_table": True, "dynamic_dependencies": dependencies,
            "compiler_vm_interpreter_symbols_absent": True, "linker_symbols_absent": True,
            "vendored_binder_support_symbols_absent": True,
            "owned_sample_reader_symbols_absent": True}
