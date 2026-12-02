"""Expose BCR-resolved LLVM sources as fully declared CMake action inputs."""

def _llvm_bcr_source_impl(ctx):
    lock = json.decode(ctx.read(ctx.attr.lock))
    anchor = ctx.path(ctx.attr.source_anchor)
    module = ctx.read(anchor)
    if 'version = "' + lock["module_version"] + '"' not in module:
        fail("Resolved LLVM module does not match third_party/llvm.lock.json")
    source = anchor.dirname
    if not source.get_child("llvm").get_child("CMakeLists.txt").exists:
        fail("BCR LLVM source does not contain llvm/CMakeLists.txt")
    python = ctx.which("python3")
    if not python:
        fail("Exposing the BCR LLVM source tree requires python3 on PATH")
    if ctx.path("src").exists:
        ctx.delete("src")
    source_entries = ["llvm", "cmake", "third-party", "LICENSE.TXT", "MODULE.bazel"]
    expose_args = [
        python,
        ctx.path(ctx.attr._exposer),
        "--source", source,
        "--destination", ctx.path("src"),
    ]
    for entry in source_entries:
        expose_args += ["--include", entry]
    exposed = ctx.execute(expose_args, timeout = 600)
    if exposed.return_code != 0:
        fail("Could not expose the BCR LLVM source tree: " + exposed.stderr)
    ctx.file("source.json", json.encode_indent({
        "schema_version": 1,
        "module": "llvm-project",
        "module_version": lock["module_version"],
        "llvm_version": lock["llvm_version"],
        "archive_integrity": lock["archive_integrity"],
        "source_root": "src",
        "source_entries": source_entries,
    }) + "\n")
    ctx.file("BUILD.bazel", """package(default_visibility = ["//visibility:public"])
exports_files(["source.json", "src/llvm/CMakeLists.txt"])
filegroup(
    name = "all_srcs",
    srcs = glob(["src/**"], allow_empty = False),
)
""")

llvm_bcr_source = repository_rule(
    implementation = _llvm_bcr_source_impl,
    attrs = {
        "source_anchor": attr.label(default = Label("@llvm_project//:MODULE.bazel")),
        "lock": attr.label(default = Label("//:third_party/llvm.lock.json")),
        "_exposer": attr.label(default = Label("//:tools/expose_source_tree.py"), allow_single_file = True),
    },
    local = True,
)

def _llvm_source_manifest_impl(ctx):
    output = ctx.actions.declare_file(ctx.label.name + ".json")
    ctx.actions.symlink(output = output, target_file = ctx.file.source)
    return [DefaultInfo(files = depset([output]))]

llvm_source_manifest = rule(
    implementation = _llvm_source_manifest_impl,
    attrs = {"source": attr.label(default = Label("@execapp_llvm_source//:source.json"), allow_single_file = True)},
)
