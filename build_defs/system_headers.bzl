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
