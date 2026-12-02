"""Declare a version-checked, content-tracked system LLVM installation."""

def _system_llvm_repository_impl(ctx):
    python = ctx.which("python3")
    requested = ctx.getenv("EXECAPP_LLVM_CONFIG")
    config = ctx.path(requested) if requested else ctx.which("llvm-config-17")
    if not python or not config:
        fail("Install LLVM 17 development files and tools (Ubuntu: llvm-17-dev llvm-17), or set EXECAPP_LLVM_CONFIG to its llvm-config")
    configured = ctx.execute([
        python, ctx.path(ctx.attr._configure), "configure",
        "--llvm-config", config, "--output", ctx.path("."),
    ], timeout = 600)
    if configured.return_code:
        fail("Could not configure system LLVM: " + configured.stderr)
    metadata = json.decode(configured.stdout)
    for path in metadata["watch_files"]:
        ctx.watch(path)
    for path in metadata["watch_trees"]:
        ctx.watch_tree(path)
    ctx.file("BUILD.bazel", """package(default_visibility = ["//visibility:public"])
exports_files(["llvm-system.json"])
filegroup(name = "files", srcs = glob(["include/**", "lib/**", "bin/**"]) + ["llvm-system.json"])
""")

system_llvm_repository = repository_rule(
    implementation = _system_llvm_repository_impl,
    attrs = {"_configure": attr.label(default = Label("//:tools/system_llvm.py"), allow_single_file = True)},
    local = True,
    configure = True,
)
