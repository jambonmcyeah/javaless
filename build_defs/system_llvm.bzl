"""Declare a version-checked, content-tracked system LLVM installation."""

def _system_llvm_repository_impl(ctx):
    python = ctx.which("python3")
    requested = ctx.getenv("EXECAPP_LLVM_CONFIG")
    lld_prefix = ctx.getenv("EXECAPP_LLD_PREFIX")
    ctx.getenv("CXX")  # The small installed-library ABI/version probe uses CXX.
    config = ctx.path(requested) if requested else ctx.which("llvm-config-17")
    if not python or not config:
        fail("Install LLVM/LLD 17 development files and tools (Ubuntu: llvm-17-dev llvm-17 liblld-17-dev), or set EXECAPP_LLVM_CONFIG and EXECAPP_LLD_PREFIX")
    arguments = [
        python, ctx.path(ctx.attr._configure), "configure",
        "--llvm-config", config, "--output", ctx.path("."),
    ]
    if lld_prefix:
        arguments += ["--lld-prefix", lld_prefix]
    configured = ctx.execute(arguments, timeout = 600)
    if configured.return_code:
        fail("Could not configure system LLVM: " + configured.stderr)
    metadata = json.decode(configured.stdout)
    for path in metadata["watch_files"]:
        ctx.watch(path)
    for path in metadata["watch_trees"]:
        ctx.watch_tree(path)
    ctx.file("BUILD.bazel", """package(default_visibility = ["//visibility:public"])
exports_files(["llvm-system.json", "bin/llvm-tblgen"])
filegroup(name = "files", srcs = glob(["include/**", "lib/**", "bin/**"]) + ["llvm-system.json"])
# TableGen actions need the recorded executable and its shared-library runtime,
# not the host development headers or LLD static archives.
filegroup(name = "tablegen_runtime", srcs = glob(["lib/*.so", "lib/*.so.*"]) + ["llvm-system.json"])
""")

system_llvm_repository = repository_rule(
    implementation = _system_llvm_repository_impl,
    attrs = {"_configure": attr.label(default = Label("//:tools/system_llvm.py"), allow_single_file = True)},
    local = True,
    configure = True,
)
