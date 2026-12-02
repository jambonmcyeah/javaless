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
