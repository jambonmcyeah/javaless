"""Run host tests with native AOSP DEX archives and installed LLVM/LLD."""

load(":native_dependencies.bzl", "NativeDependencyInfo")

def _local_host_test_impl(ctx):
    script = ctx.actions.declare_file(ctx.label.name + ".sh")
    dependencies = []
    exports = []
    for kind, target in [("aosp_dex", ctx.attr.dex_dependency),
                         ("aosp_binder", ctx.attr.binder_dependency),
                         ("llvm", ctx.attr.llvm_dependency)]:
        dependency = target[NativeDependencyInfo]
        if dependency.kind != kind or dependency.platform != "host":
            fail(kind + " must be a host native dependency")
        dependencies += dependency.files.to_list()
        suffix = "/bin/llvm-config" if kind == "llvm" else "/" + dependency.manifest.rsplit("/", 1)[-1]
        variable = {"llvm": "LLVM_CONFIG", "aosp_dex": "EXECAPP_DEX_MANIFEST",
                    "aosp_binder": "EXECAPP_BINDER_MANIFEST"}[kind]
        exports.append('export %s="${TEST_SRCDIR}/${TEST_WORKSPACE}/%s%s"' % (variable, dependency.runfiles_root, suffix))
        if kind == "llvm":
            exports.append('export EXECAPP_SYSTEM_LLVM_PREFIX="${TEST_SRCDIR}/${TEST_WORKSPACE}/%s"' % dependency.runfiles_root)
    ctx.actions.write(
        script,
        """#!/usr/bin/env bash
set -euo pipefail
cd "${TEST_SRCDIR}/${TEST_WORKSPACE}"
%s
exec python3 "%s"
""" % ("\n".join(exports), ctx.file.runner.short_path),
        is_executable = True,
    )
    return [DefaultInfo(
        executable = script,
        runfiles = ctx.runfiles(files = ctx.files.srcs + [ctx.file.runner] + dependencies),
    )]

local_host_test = rule(
    implementation = _local_host_test_impl,
    attrs = {
        "srcs": attr.label_list(allow_files = True),
        "runner": attr.label(mandatory = True, allow_single_file = True),
        "dex_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
        "binder_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
        "llvm_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
    },
    test = True,
)
