"""Local Android actions without direct rules_cc or rules_python dependencies."""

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
        inputs = depset(ctx.files.srcs + ctx.files._toolchain_files + [ctx.file._toolchain_config]),
        outputs = outputs,
        mnemonic = "Android17ExecApks",
        progress_message = "Generating NDK AIDL, compiling native code, and signing Android 17 APKs",
        use_default_shell_env = True,
        execution_requirements = {"no-remote": "1"},
    )
    return [DefaultInfo(files = depset(outputs))]

android17_apks = rule(
    implementation = _android17_apks_impl,
    attrs = {
        "srcs": attr.label_list(allow_files = True),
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
    ctx.actions.write(
        script,
        """#!/usr/bin/env bash
set -euo pipefail
cd "${TEST_SRCDIR}/${TEST_WORKSPACE}"
exec python3 "%s"
""" % ctx.file.runner.short_path,
        is_executable = True,
    )
    return [DefaultInfo(
        executable = script,
        runfiles = ctx.runfiles(files = ctx.files.srcs + [ctx.file.runner]),
    )]

local_host_test = rule(
    implementation = _local_host_test_impl,
    attrs = {
        "srcs": attr.label_list(allow_files = True),
        "runner": attr.label(mandatory = True, allow_single_file = True),
    },
    test = True,
)
