#!/usr/bin/env python3
"""Expose installed LLVM/LLD 17 as declared Bazel inputs, without rebuilding them.

Android still uses the locked BCR LLVM source. Host tests link this installation's
shared library, and Android generation uses its version-checked TableGen tool.
The manifest records actual versions and content hashes, never the BCR version.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import subprocess
import sys
import tempfile


COMPONENTS = ("core", "codegen", "nativecodegen", "object")
REQUIRED_MAJOR = 17
LLD_LIBRARIES = ("lib/liblldELF.a", "lib/liblldCommon.a")
LLD_SYSTEM_LIBRARIES = ("-lz", "-lzstd")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def files_under(directory: Path) -> dict[str, Path]:
    """Expand directory aliases so Bazel can declare individual file inputs."""
    files: dict[str, Path] = {}
    pending = [(directory, frozenset())]
    while pending:
        current, ancestors = pending.pop()
        real = current.resolve(strict=True)
        if real in ancestors:
            raise ValueError(f"Cyclic LLVM include directory: {current}")
        for path in sorted(current.iterdir()):
            if path.is_dir():
                pending.append((path, ancestors | {real}))
            elif path.is_file():
                files[path.relative_to(directory).as_posix()] = path.resolve(strict=True)
            else:
                raise ValueError(f"Unsupported LLVM include entry: {path}")
            if len(files) + len(pending) > 100000:
                raise ValueError("LLVM include tree exceeds the file limit")
    if not files:
        raise ValueError(f"Missing LLVM public headers: {directory}")
    return files


def headers_sha256(directory: Path) -> str:
    digest = hashlib.sha256()
    for relative, path in sorted(files_under(directory).items()):
        digest.update(relative.encode() + b"\0" + bytes.fromhex(sha256(path)))
    return digest.hexdigest()


def query(config: Path, *arguments: str) -> str:
    return subprocess.check_output([str(config), *arguments], text=True).strip()


def require_version(version: str, description: str) -> None:
    if not re.fullmatch(r"17\.\d+\.\d+(?:[-+].*)?", version):
        raise ValueError(f"{description} must be LLVM 17, found {version!r}")


def link(source: Path, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.symlink_to(source.resolve(strict=True))


def probe_lld(include: Path, lld_include: Path, libraries: list[Path],
              lld_libraries: list[Path], cpp_flags: list[str],
              system_flags: list[str]) -> tuple[str, str]:
    """Identify the installed ELF driver by actually linking its public API.

    Some distro development packages omit generated Version.inc. Calling the
    installed driver avoids synthesizing that header or trusting the version of
    an unrelated ld.lld found on PATH. This compiles only the small consumer,
    never LLVM or LLD source code.
    """
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    if not compiler:
        raise ValueError("CXX must name a host C++ compiler")
    with tempfile.TemporaryDirectory(prefix="execapp-system-lld-") as temporary:
        directory = Path(temporary)
        source = directory / "probe.cpp"
        executable = directory / "probe"
        source.write_text(LLD_VERSION_PROBE, encoding="utf-8")
        command = [*compiler, "-std=c++23", "-I" + str(include), "-I" + str(lld_include),
                   *cpp_flags, str(source), "-Wl,--start-group", *map(str, lld_libraries),
                   "-Wl,--end-group", *map(str, libraries), *system_flags,
                   *LLD_SYSTEM_LIBRARIES, "-o", str(executable)]
        for parent in sorted({path.resolve().parent for path in libraries}):
            command.extend(["-Xlinker", "-rpath", "-Xlinker", str(parent)])
        compiled = subprocess.run(command, text=True, capture_output=True, timeout=120)
        if compiled.returncode:
            raise ValueError("Cannot link installed LLD ELF/Common with system LLVM: " + compiled.stderr.strip())
        executed = subprocess.run([str(executable)], text=True, capture_output=True, timeout=30)
        if executed.returncode:
            raise ValueError("Installed LLD version probe failed: " + executed.stderr.strip())
        output = executed.stdout.strip()
        matched = re.search(r"\bLLD\s+(\S+)", output)
        if not matched:
            raise ValueError("Cannot identify the installed LLD ELF driver version")
        require_version(matched.group(1), "System LLD ELF driver")
        return matched.group(1), output


def configure(config: Path, output: Path, *, lld_prefix: Path | None = None) -> dict:
    config = config.expanduser().absolute()
    output = output.absolute()
    version = query(config, "--version")
    require_version(version, "System llvm-config")
    include = Path(query(config, "--includedir"))
    bindir = Path(query(config, "--bindir"))
    tblgen = bindir / "llvm-tblgen"
    tblgen_output = query(tblgen, "--version")
    match = re.search(r"LLVM version\s+(\S+)", tblgen_output)
    if not match:
        raise ValueError("Cannot identify the system llvm-tblgen version")
    require_version(match.group(1), "System llvm-tblgen")
    if match.group(1) != version:
        raise ValueError("System llvm-config and llvm-tblgen versions differ")
    header = (include / "llvm/Config/llvm-config.h").read_text()
    major = re.search(r"#define\s+LLVM_VERSION_MAJOR\s+(\d+)", header)
    if not major or int(major.group(1)) != REQUIRED_MAJOR:
        raise ValueError("System LLVM headers do not match LLVM 17")
    libraries = [Path(value) for value in shlex.split(query(config, "--link-shared", "--libfiles", *COMPONENTS))]
    if not libraries or any(not path.is_file() or ".so" not in path.name for path in libraries):
        raise ValueError("System LLVM requires its installed shared library (Linux .so)")
    system_flags = shlex.split(query(config, "--link-shared", "--system-libs", *COMPONENTS))
    if any(flag != "-pthread" and not re.fullmatch(r"-l[A-Za-z0-9_+.-]+", flag) for flag in system_flags):
        raise ValueError("Unsupported system LLVM link flags")
    cpp_flags = [flag for flag in shlex.split(query(config, "--cppflags")) if flag != "-I" + str(include)]
    if any(not re.fullmatch(r"-[DU][A-Za-z_][A-Za-z0-9_]*(?:=[^\r\n]*)?", flag) for flag in cpp_flags):
        raise ValueError("Unsupported system LLVM preprocessor flags")
    host_target = query(config, "--host-target")
    if not re.fullmatch(r"[A-Za-z0-9_.+-]+", host_target):
        raise ValueError("Invalid system LLVM host target")
    if lld_prefix is None:
        lld_prefix = Path(query(config, "--prefix"))
    lld_prefix = lld_prefix.expanduser().absolute()
    lld_include = lld_prefix / "include"
    lld_libraries = [lld_prefix / relative for relative in LLD_LIBRARIES]
    if not (lld_include / "lld/Common/Driver.h").is_file() or any(
            not path.is_file() for path in lld_libraries):
        raise ValueError("System LLVM requires matching liblld-17-dev ELF/Common libraries and headers")
    lld_version, lld_version_output = probe_lld(include, lld_include, libraries, lld_libraries,
                                                cpp_flags, system_flags)
    if lld_version != version:
        raise ValueError(f"System LLVM and LLD versions differ: {version} versus {lld_version}")
    output.mkdir(parents=True, exist_ok=True)
    headers = files_under(include)
    headers.update({"lld/" + relative: path for relative, path in files_under(lld_include / "lld").items()})
    for relative, path in headers.items():
        link(path, output / "include" / relative)
    library_paths: list[str] = []
    library_files: dict[str, Path] = {}
    for path in libraries:
        library_paths.append("lib/" + path.name)
        # Keep the real filename too: Linux's dynamic loader resolves SONAME,
        # not necessarily the development symlink used by the linker.
        for name in {path.name, path.resolve().name}:
            relative = "lib/" + name
            library_files[relative] = path
            if not (output / relative).exists():
                link(path, output / relative)
    for relative, path in zip(LLD_LIBRARIES, lld_libraries, strict=True):
        library_files[relative] = path
        link(path, output / relative)
    tools = {"bin/llvm-config.system": config, "bin/llvm-tblgen": tblgen}
    for relative, path in tools.items():
        link(path, output / relative)
    # This small adapter returns the recorded system identity while relocating
    # include/library paths into Bazel's sandbox or test runfiles directory.
    adapter = output / "bin/llvm-config"
    adapter.write_text(CONFIG_ADAPTER, encoding="utf-8")
    adapter.chmod(0o755)
    manifest = {
        "schema_version": 1, "name": "LLVM", "origin": "system",
        "llvm_version": version, "tablegen_version": match.group(1),
        "lld_version": lld_version, "lld_version_output": lld_version_output,
        "lld_drivers": ["ELF"], "lld_static_libraries": list(LLD_LIBRARIES),
        "lld_system_libraries": list(LLD_SYSTEM_LIBRARIES),
        "required_major": REQUIRED_MAJOR, "host_system": platform.system(),
        "host_machine": platform.machine(), "host_target": host_target, "include_directory": "include",
        "preprocessor_flags": cpp_flags,
        "shared_libraries": list(dict.fromkeys(library_paths)),
        "system_libraries": system_flags,
        "library_sha256": {relative: sha256(path) for relative, path in sorted(library_files.items())},
        "headers_sha256": headers_sha256(output / "include"),
        "tool_sha256": {relative: sha256(output / relative) for relative in (*tools, "bin/llvm-config")},
    }
    (output / "llvm-system.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    verify_install(output)
    return {
        "llvm_version": version, "lld_version": lld_version,
        # Watch aliases as well as their current targets: package upgrades may
        # retarget a symlink while leaving the old file present and unchanged.
        "watch_files": sorted({str(value) for path in [config, tblgen, *libraries, *lld_libraries,
                                                        include, *include.iterdir(), lld_include / "lld"]
                               for value in (path.absolute(), path.resolve())}),
        "watch_trees": sorted({str(include.absolute()), str(include.resolve()),
                               *(str(path.resolve()) for path in include.iterdir() if path.is_dir()),
                               str((lld_include / "lld").absolute()), str((lld_include / "lld").resolve())}),
    }


def verify_install(prefix: Path) -> dict:
    manifest = json.loads((prefix / "llvm-system.json").read_text())
    expected = {"schema_version": 1, "name": "LLVM", "origin": "system", "required_major": REQUIRED_MAJOR,
                "host_system": platform.system(), "host_machine": platform.machine(), "include_directory": "include"}
    for key, value in expected.items():
        if manifest.get(key) != value:
            raise ValueError(f"System LLVM manifest {key} does not match this host")
    require_version(manifest["llvm_version"], "System LLVM manifest")
    if manifest["tablegen_version"] != manifest["llvm_version"]:
        raise ValueError("System LLVM TableGen version mismatch")
    if manifest.get("lld_version") != manifest["llvm_version"] or manifest.get("lld_drivers") != ["ELF"]:
        raise ValueError("System LLVM/LLD version or embedded driver mismatch")
    if manifest.get("lld_static_libraries") != list(LLD_LIBRARIES) or not set(LLD_LIBRARIES) <= set(
            manifest.get("library_sha256", {})):
        raise ValueError("Missing system LLD ELF/Common library checksums")
    if manifest.get("lld_system_libraries") != list(LLD_SYSTEM_LIBRARIES):
        raise ValueError("Unexpected system LLD compression library flags")
    libraries = manifest.get("shared_libraries", [])
    if not libraries or not set(libraries) <= set(manifest.get("library_sha256", {})):
        raise ValueError("Missing system LLVM shared library checksums")
    tools = manifest.get("tool_sha256", {})
    if set(tools) != {"bin/llvm-config", "bin/llvm-config.system", "bin/llvm-tblgen"}:
        raise ValueError("Missing system LLVM tool checksums")
    for relative, checksum in {**manifest["library_sha256"], **tools}.items():
        if not re.fullmatch(r"(?:bin|lib)/[A-Za-z0-9_.+-]+", relative):
            raise ValueError("Invalid system LLVM input path")
        if sha256(prefix / relative) != checksum:
            raise ValueError(f"System LLVM input checksum changed: {relative}")
    if headers_sha256(prefix / "include") != manifest["headers_sha256"]:
        raise ValueError("System LLVM header checksum changed")
    if not (prefix / "include/lld/Common/Driver.h").is_file():
        raise ValueError("Missing system LLD public interface")
    return manifest


LLD_VERSION_PROBE = '''#include <lld/Common/Driver.h>
#include <llvm/Support/raw_ostream.h>
#include <array>
LLD_HAS_DRIVER(elf)
int main() {
  const char* arguments[] = {"ld.lld", "--version"};
  const std::array drivers{lld::DriverDef{lld::Gnu, &lld::elf::link}};
  const auto result = lld::lldMain(arguments, llvm::outs(), llvm::errs(), drivers);
  return result.retCode;
}
'''


CONFIG_ADAPTER = '''#!/usr/bin/env python3
"""Relocatable query adapter for a recorded, real system LLVM installation."""
import json
from pathlib import Path
import shlex
import sys
root = Path(__file__).absolute().parents[1]
manifest = json.loads((root / "llvm-system.json").read_text())
values = {
    "--version": manifest["llvm_version"], "--prefix": str(root),
    "--includedir": str(root / "include"), "--libdir": str(root / "lib"),
    "--bindir": str(root / "bin"), "--shared-mode": "shared",
    "--host-target": manifest["host_target"],
    "--cppflags": shlex.join(["-I" + str(root / "include"), *manifest["preprocessor_flags"]]),
    "--ldflags": shlex.join(["-L" + str(root / "lib")]),
    "--libs": shlex.join([str(root / path) for path in manifest["shared_libraries"]]),
    "--libfiles": shlex.join([str(root / path) for path in manifest["shared_libraries"]]),
    "--system-libs": shlex.join(manifest["system_libraries"]),
}
result = []
for argument in sys.argv[1:]:
    if argument in values:
        result.append(values[argument])
    elif argument not in ("--link-shared", "core", "codegen", "nativecodegen", "object"):
        sys.exit("Unsupported system LLVM adapter query: " + argument)
print("\\n".join(result))
'''


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    setup = commands.add_parser("configure")
    setup.add_argument("--llvm-config", type=Path, required=True)
    setup.add_argument("--output", type=Path, required=True)
    setup.add_argument("--lld-prefix", type=Path,
                       help="Matching installed LLD prefix; defaults to llvm-config --prefix")
    check = commands.add_parser("verify-install")
    check.add_argument("--prefix", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == "configure":
            print(json.dumps(configure(args.llvm_config, args.output, lld_prefix=args.lld_prefix)))
        else:
            print(json.dumps(verify_install(args.prefix), indent=2, sort_keys=True))
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
        print(f"system_llvm: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
