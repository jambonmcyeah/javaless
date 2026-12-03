"""Declare third-party headers without suppressing warnings in project headers."""

load("@rules_cc//cc/common:cc_common.bzl", "cc_common")
load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")

def _system_headers_impl(ctx):
    prefix = "/".join([part for part in [ctx.label.workspace_root, ctx.label.package] if part])
    roots = [prefix + "/" + path if prefix else path for path in ctx.attr.includes]
    return [
        DefaultInfo(files = depset(ctx.files.hdrs)),
        CcInfo(compilation_context = cc_common.create_compilation_context(
            headers = depset(ctx.files.hdrs),
            system_includes = depset(roots),
        )),
    ]

system_headers = rule(
    implementation = _system_headers_impl,
    attrs = {
        "hdrs": attr.label_list(allow_files = True),
        "includes": attr.string_list(),
    },
)

def _system_library_impl(ctx):
    info = ctx.attr.dependency[CcInfo]
    compilation = info.compilation_context
    # Imported library search paths refer exclusively to its upstream headers.
    # Preserve quote roots: these can include the consumer workspace itself and
    # must never make project headers exempt from diagnostics.
    return [
        DefaultInfo(files = ctx.attr.dependency[DefaultInfo].files),
        CcInfo(
            compilation_context = cc_common.create_compilation_context(
                headers = compilation.headers,
                system_includes = depset(transitive = [compilation.system_includes, compilation.includes]),
                quote_includes = compilation.quote_includes,
                framework_includes = compilation.framework_includes,
                defines = compilation.defines,
                local_defines = compilation.local_defines,
            ),
            linking_context = info.linking_context,
        ),
    ]

system_library = rule(
    implementation = _system_library_impl,
    attrs = {
        "dependency": attr.label(mandatory = True, providers = [CcInfo]),
    },
)
