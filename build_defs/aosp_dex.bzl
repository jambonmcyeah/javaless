"""Native AOSP DEX archives and provenance for bootstrap and host tests."""

load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")
load("//build_defs:native_dependencies.bzl", "NativeDependencyInfo")
load("//third_party/aosp_dex:build_config.bzl", "AOSP_DEX_INCLUDE_DIRS")

def _aosp_dex_dependency_impl(ctx):
    android = ctx.target_platform_has_constraint(ctx.attr._android[platform_common.ConstraintValueInfo])
    if android != (ctx.attr.platform == "android"):
        fail("AOSP DEX dependency platform does not match its configured toolchain")
    if ctx.target_platform_has_constraint(ctx.attr._arm64[platform_common.ConstraintValueInfo]):
        architecture = "aarch64"
        abi = "arm64-v8a"
    elif ctx.target_platform_has_constraint(ctx.attr._x86_64[platform_common.ConstraintValueInfo]):
        architecture = "x86_64"
        abi = "x86_64"
    else:
        fail("AOSP DEX bootstrap supports only 64-bit ARM and x86 hosts/targets")
    cc = ctx.attr.dependency[CcInfo]
    archives = {}
    link_flags = []
    for linker_input in cc.linking_context.linker_inputs.to_list():
        link_flags += linker_input.user_link_flags
        for library in linker_input.libraries:
            archive = library.pic_static_library or library.static_library
            if archive == None:
                fail("AOSP DEX dependency must supply static archives")
            archives[archive.path] = archive
    if not archives:
        fail("AOSP DEX dependency exposes no native archives")
    plan = ctx.actions.declare_file(ctx.label.name + ".inputs.json")
    manifest = ctx.actions.declare_file(ctx.label.name + "-build.json")
    ctx.actions.write(plan, json.encode_indent({
        "schema_version": 1,
        "target": {"platform": ctx.attr.platform, "architecture": architecture,
                   "abi": abi if android else None, "api": 37 if android else None},
        "archives": [{"path": file.path, "runfiles_path": file.short_path}
                     for file in archives.values()],
        "source_manifest": ctx.file.source_manifest.path,
        "source_files": {file.short_path: file.path for file in ctx.files.source_files},
        "include_roots": ["third_party/aosp_dex/" + path for path in AOSP_DEX_INCLUDE_DIRS],
        "defines": cc.compilation_context.defines.to_list(),
        "link_flags": link_flags,
    }) + "\n")
    inputs = [plan, ctx.file.source_manifest] + ctx.files.source_files + archives.values()
    ctx.actions.run(
        executable = ctx.executable._recorder,
        tools = [ctx.attr._recorder[DefaultInfo].files_to_run],
        arguments = ["--plan", plan.path, "--output", manifest.path],
        inputs = inputs,
        outputs = [manifest],
        mnemonic = "AospDexProvenance",
        progress_message = "Recording selected AOSP DEX native sources and archives",
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
    )
    files = depset([manifest] + archives.values() + ctx.files.source_files)
    return [
        cc,
        DefaultInfo(files = files, runfiles = ctx.runfiles(transitive_files = files)),
        NativeDependencyInfo(
            prefix = None,
            root = manifest.dirname,
            runfiles_root = manifest.short_path.rsplit("/", 1)[0] if "/" in manifest.short_path else ".",
            files = files,
            manifest = manifest.path,
            kind = "aosp_dex",
            platform = ctx.attr.platform,
        ),
    ]

aosp_dex_dependency = rule(
    implementation = _aosp_dex_dependency_impl,
    attrs = {
        "platform": attr.string(mandatory = True, values = ["host", "android"]),
        "dependency": attr.label(default = Label("//third_party/aosp_dex:dexfile"), providers = [CcInfo]),
        "source_manifest": attr.label(default = Label("//third_party/aosp_dex:UPSTREAM.json"), allow_single_file = True),
        "source_files": attr.label(default = Label("//third_party/aosp_dex:source_files")),
        "_recorder": attr.label(default = Label("//:tools/aosp_dex_dependency.py"), executable = True, allow_single_file = True, cfg = "exec"),
        "_android": attr.label(default = Label("@platforms//os:android")),
        "_arm64": attr.label(default = Label("@platforms//cpu:aarch64")),
        "_x86_64": attr.label(default = Label("@platforms//cpu:x86_64")),
    },
)
