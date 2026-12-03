"""Generate synchronized C ABI, C++ calls and LLVM bindings from resolved AIDL."""

def _aidl_bindings_impl(ctx):
    c_header = ctx.actions.declare_file(ctx.label.name + ".h")
    cpp_header = ctx.actions.declare_file(ctx.label.name + ".hpp")
    llvm_header = ctx.actions.declare_file(ctx.label.name + "_llvm.hpp")
    args = ctx.actions.args()
    args.add("--unit", ctx.attr.unit)
    args.add("--c-header", c_header.path)
    args.add("--cpp-header", cpp_header.path)
    args.add("--llvm-header", llvm_header.path)
    args.add("--header-include", c_header.short_path)
    args.add("--platform", ctx.attr.platform)
    args.add("--revision", ctx.attr.revision)
    args.add("--frontend-revision", ctx.attr.frontend_revision)
    for root in ctx.attr.include_roots:
        args.add("-I", root)
    if ctx.attr.allow_external_codecs:
        args.add("--allow-external-codecs")
    if not ctx.file.semantic_projection:
        for source in ctx.files.semantic_schemas:
            args.add("--semantic-schema", source.path)
        for root in ctx.attr.semantic_include_roots:
            args.add("--semantic-include", root)
        if ctx.files.semantic_schemas:
            args.add("--semantic-revision", ctx.attr.semantic_revision)
            args.add("--semantic-platform", ctx.attr.platform)
        for evidence in ctx.files.semantic_evidence:
            args.add("--semantic-evidence", evidence.path)
        for record in ctx.attr.sized_semantic_records:
            args.add("--sized-semantic-record", record)
    args.add("--")
    args.add_all(ctx.files.srcs)
    inputs = ctx.files.srcs + ctx.files.imports + ctx.files.semantic_schemas + ctx.files.semantic_imports + ctx.files.semantic_evidence
    command = ctx.executable.generator
    arguments = [args]
    tools = []
    if ctx.file.semantic_projection:
        inputs.append(ctx.file.semantic_projection)
        manifest_args = ctx.actions.args()
        manifest_args.add("--generator", ctx.executable.generator.path)
        manifest_args.add("--semantic-projection", ctx.file.semantic_projection.path)
        manifest_args.add("--")
        arguments = [manifest_args, args]
        command = ctx.executable._projection_generator
        tools.append(ctx.attr.generator[DefaultInfo].files_to_run)
    ctx.actions.run(
        executable = command,
        arguments = arguments,
        inputs = depset(inputs),
        tools = tools,
        outputs = [c_header, cpp_header, llvm_header],
        mnemonic = "AidlCodecBindings",
        progress_message = "Generating C, C++ and LLVM bindings for %s" % ctx.label,
    )
    return [
        DefaultInfo(files = depset([c_header, cpp_header, llvm_header])),
        OutputGroupInfo(c = depset([c_header]), cpp = depset([cpp_header]), llvm = depset([llvm_header])),
    ]

aidl_bindings = rule(
    implementation = _aidl_bindings_impl,
    attrs = {
        "srcs": attr.label_list(allow_files = [".aidl"], mandatory = True),
        "imports": attr.label_list(allow_files = [".aidl"]),
        "include_roots": attr.string_list(),
        "unit": attr.string(mandatory = True),
        "platform": attr.string(mandatory = True),
        "revision": attr.string(mandatory = True),
        "frontend_revision": attr.string(default = "9a94664f74536bf28010207fd1804b04c6435e2c"),
        "allow_external_codecs": attr.bool(default = False),
        "semantic_schemas": attr.label_list(allow_files = [".aidl"]),
        "semantic_projection": attr.label(allow_single_file = [".json"]),
        "semantic_imports": attr.label_list(allow_files = [".aidl"]),
        "semantic_include_roots": attr.string_list(),
        "semantic_revision": attr.string(),
        "semantic_evidence": attr.label_list(allow_files = True),
        "sized_semantic_records": attr.string_list(),
        # Version selection is an explicit dependency. The rule never defaults
        # arbitrary source inputs to an Android 17 generator.
        "generator": attr.label(mandatory = True, executable = True, cfg = "exec"),
        "_projection_generator": attr.label(default = "//tools/aidl_codegen:generate_projection", executable = True, cfg = "exec"),
    },
)
