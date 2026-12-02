"""Expose pinned LLVM sources with project-owned native Bazel definitions."""

load("//third_party/llvm_bazel:files.bzl", "LLVM_BAZEL_OVERLAY_FILES", "llvm_bazel_overlay_path")

def _llvm_native_source_impl(ctx):
    python = ctx.which("python3")
    if not python:
        fail("Preparing the vendored LLVM Bazel overlay requires python3")
    anchor = ctx.path(ctx.attr.source_anchor)
    overlay = []
    for source in ctx.attr._overlay:
        path = source.name[len("overlay/"):]
        if path.endswith("BUILD.bazel.in"):
            path = path[:-3]
        overlay.append({"path": path, "file": str(ctx.path(source))})
    ctx.file("overlay-inputs.json", json.encode(overlay))
    configured = ctx.execute([
        python, ctx.path(ctx.attr._builder),
        "--source", anchor.dirname, "--destination", ctx.path("."),
        "--overlay-inputs", ctx.path("overlay-inputs.json"),
        "--upstream", ctx.path(ctx.attr._upstream),
        "--lock", ctx.path(ctx.attr.lock), "--target", ctx.attr.target,
        "--exposer", ctx.path(ctx.attr._exposer),
    ], timeout = 600)
    if configured.return_code:
        fail("Could not prepare the vendored LLVM Bazel overlay: " + configured.stderr)
    ctx.delete("overlay-inputs.json")

llvm_native_source = repository_rule(
    implementation = _llvm_native_source_impl,
    attrs = {
        "target": attr.string(mandatory = True, values = ["AArch64", "X86"]),
        "source_anchor": attr.label(default = Label("@llvm_project//:MODULE.bazel")),
        "lock": attr.label(default = Label("//:third_party/llvm.lock.json")),
        "_overlay": attr.label_list(default = [
            Label("//third_party/llvm_bazel:" + llvm_bazel_overlay_path(path))
            for path in LLVM_BAZEL_OVERLAY_FILES
        ], allow_files = True),
        "_upstream": attr.label(default = Label("//third_party/llvm_bazel:UPSTREAM.json"), allow_single_file = True),
        "_builder": attr.label(default = Label("//:tools/overlay_llvm_source.py"), allow_single_file = True),
        "_exposer": attr.label(default = Label("//:tools/expose_source_tree.py"), allow_single_file = True),
    },
    local = True,
)

def _llvm_bcr_source_impl(ctx):
    lock = json.decode(ctx.read(ctx.attr.lock))
    anchor = ctx.path(ctx.attr.source_anchor)
    module = ctx.read(anchor)
    if 'version = "' + lock["module_version"] + '"' not in module:
        fail("Resolved LLVM module does not match third_party/llvm.lock.json")
    source = anchor.dirname
    for project in ["llvm", "lld"]:
        if not source.get_child(project).get_child("CMakeLists.txt").exists:
            fail("BCR LLVM source does not contain " + project + "/CMakeLists.txt")
    python = ctx.which("python3")
    if not python:
        fail("Exposing the BCR LLVM source tree requires python3 on PATH")
    if ctx.path("src").exists:
        ctx.delete("src")
    source_entries = ["llvm", "lld", "cmake", "third-party", "LICENSE.TXT", "MODULE.bazel"]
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
