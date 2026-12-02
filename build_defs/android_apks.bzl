"""Local Android actions without direct rules_cc or rules_python dependencies."""

load(":native_dependencies.bzl", "NativeDependencyInfo")

def _android17_apks_impl(ctx):
    outputs = [
        ctx.outputs.debug_apk,
        ctx.outputs.release_apk,
        ctx.outputs.build_report,
        ctx.outputs.generated_aidl,
        ctx.outputs.native_libraries,
    ]
    args = ctx.actions.args()
    args.add("--project-root", ".")
    args.add("--toolchain-config", ctx.file._toolchain_config.path)
    dependencies = []
    for kind, target in [("lief", ctx.attr.lief_dependency), ("llvm", ctx.attr.llvm_dependency)]:
        dependency = target[NativeDependencyInfo]
        if dependency.kind != kind or dependency.platform != "android":
            fail(kind + " must be the Android native dependency")
        args.add("--" + kind + "-prefix", dependency.prefix.path)
        dependencies += dependency.files.to_list()
    args.add("--application-id", ctx.attr.application_id)
    args.add("--toolkit-frame-rate-fields", ctx.attr.toolkit_frame_rate_fields)
    args.add("--client-surfaces", ctx.attr.client_surfaces)
    args.add("--intent-creator-token-field", ctx.attr.intent_creator_token_field)
    args.add("--debug-apk", ctx.outputs.debug_apk.path)
    args.add("--release-apk", ctx.outputs.release_apk.path)
    args.add("--build-report", ctx.outputs.build_report.path)
    args.add("--generated-aidl", ctx.outputs.generated_aidl.path)
    args.add("--native-libraries", ctx.outputs.native_libraries.path)
    if ctx.attr.reflection_start_seq:
        args.add("--reflection-start-seq")
    ctx.actions.run(
        executable = ctx.executable._builder,
        arguments = [args],
        inputs = depset(ctx.files.srcs + ctx.files._toolchain_files + [ctx.file._toolchain_config] + dependencies),
        outputs = outputs,
        mnemonic = "Android17ExecApks",
        progress_message = "Generating NDK AIDL, compiling native code, and signing Android 17 APKs",
        use_default_shell_env = True,
        execution_requirements = {"no-remote-exec": "1"},
    )
    return [DefaultInfo(files = depset(outputs))]

android17_apks = rule(
    implementation = _android17_apks_impl,
    attrs = {
        "srcs": attr.label_list(allow_files = True),
        "lief_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo]),
        "llvm_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo]),
        "application_id": attr.string(default = "dev.execapp"),
        "reflection_start_seq": attr.bool(default = False),
        "toolkit_frame_rate_fields": attr.int(default = 1, values = [0, 1]),
        "client_surfaces": attr.int(default = 1, values = [0, 1]),
        "intent_creator_token_field": attr.int(default = 1, values = [0, 1]),
        "_builder": attr.label(default = Label("//:tools/build_apk.py"), executable = True, allow_single_file = True, cfg = "exec"),
        "_toolchain_config": attr.label(default = Label("@android17_toolchain//:toolchain.json"), allow_single_file = True),
        "_toolchain_files": attr.label(default = Label("@android17_toolchain//:files")),
    },
    outputs = {
        "debug_apk": "%{name}-debug.apk",
        "release_apk": "%{name}-release.apk",
        "build_report": "%{name}-build-report.json",
        "generated_aidl": "%{name}-generated-aidl.zip",
        "native_libraries": "%{name}-native-libraries.zip",
    },
)

def _local_host_test_impl(ctx):
    script = ctx.actions.declare_file(ctx.label.name + ".sh")
    dependencies = []
    exports = []
    for kind, target in [("lief", ctx.attr.lief_dependency), ("llvm", ctx.attr.llvm_dependency)]:
        dependency = target[NativeDependencyInfo]
        if dependency.kind != kind or dependency.platform != "host":
            fail(kind + " must be a host native dependency")
        dependencies += dependency.files.to_list()
        suffix = "/bin/llvm-config" if kind == "llvm" else ""
        variable = "LLVM_CONFIG" if kind == "llvm" else "EXECAPP_LIEF_PREFIX"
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
        "lief_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
        "llvm_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
    },
    test = True,
)
