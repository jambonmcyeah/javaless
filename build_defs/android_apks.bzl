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
    exports.append('export EXECAPP_RECT_CODEC_FIXTURE="${TEST_SRCDIR}/${TEST_WORKSPACE}/%s"' % ctx.executable.rect_fixture.short_path)
    exports.append('export EXECAPP_RECT_CODEC_HEADER="${TEST_SRCDIR}/${TEST_WORKSPACE}/%s"' % ctx.file.rect_header.short_path)
    runfiles = ctx.runfiles(files = ctx.files.srcs + [ctx.file.runner, ctx.file.rect_header, ctx.executable.rect_fixture] + dependencies)
    # Native tools carry their runtime libraries in runfiles (including the
    # installed host LLVM DSO). A path to their executable alone is insufficient.
    runfiles = runfiles.merge(ctx.attr.rect_fixture[DefaultInfo].default_runfiles)
    runfiles = runfiles.merge(ctx.attr.rect_fixture[DefaultInfo].data_runfiles)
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
        runfiles = runfiles,
    )]

local_host_test = rule(
    implementation = _local_host_test_impl,
    attrs = {
        "srcs": attr.label_list(allow_files = True),
        "runner": attr.label(mandatory = True, allow_single_file = True),
        "dex_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
        "binder_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
        "llvm_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
        "rect_fixture": attr.label(mandatory = True, executable = True, cfg = "exec"),
        "rect_header": attr.label(mandatory = True, allow_single_file = True),
    },
    test = True,
)
