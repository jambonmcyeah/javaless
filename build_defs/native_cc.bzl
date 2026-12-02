"""Embed the selected public NDK Binder link stub in bootstrap only."""

def _embedded_native_link_stub_impl(ctx):
    if not ctx.target_platform_has_constraint(ctx.attr._android[platform_common.ConstraintValueInfo]):
        fail("embedded_native_link_stub requires an Android target platform")
    if ctx.target_platform_has_constraint(ctx.attr._arm64[platform_common.ConstraintValueInfo]):
        stub = ctx.file._arm64_stub
    elif ctx.target_platform_has_constraint(ctx.attr._x86_64[platform_common.ConstraintValueInfo]):
        stub = ctx.file._x86_64_stub
    else:
        fail("embedded_native_link_stub supports only Android arm64-v8a and x86_64")
    output = ctx.actions.declare_file(ctx.label.name + ".cpp")
    arguments = ctx.actions.args()
    arguments.add("--input", stub)
    arguments.add("--output", output)
    ctx.actions.run(
        executable = ctx.executable._embedder,
        tools = [ctx.attr._embedder[DefaultInfo].files_to_run],
        arguments = [arguments],
        inputs = [stub],
        outputs = [output],
        mnemonic = "EmbedNativeBinderLinkStub",
        progress_message = "Embedding the selected API37 NDK Binder link stub before exec",
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
    )
    return [DefaultInfo(files = depset([output]))]

embedded_native_link_stub = rule(
    implementation = _embedded_native_link_stub_impl,
    attrs = {
        "_embedder": attr.label(default = Label("//:tools/embed_native_link_stub.py"), executable = True, allow_single_file = True, cfg = "exec"),
        "_arm64_stub": attr.label(default = Label("@android17_toolchain//:binder_link_stub_arm64"), allow_single_file = True),
        "_x86_64_stub": attr.label(default = Label("@android17_toolchain//:binder_link_stub_x86_64"), allow_single_file = True),
        "_android": attr.label(default = Label("@platforms//os:android")),
        "_arm64": attr.label(default = Label("@platforms//cpu:aarch64")),
        "_x86_64": attr.label(default = Label("@platforms//cpu:x86_64")),
    },
    doc = "Embed the selected real NDK link stub as a bootstrap-only C++ source.",
)
