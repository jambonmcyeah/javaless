"""Forward LLVM's native CcInfo and record the exact Android link inputs.

Every C++/assembly compilation remains an upstream Bazel action. This rule
records provenance only; it does not configure, build, or copy an installation.
"""

load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")
load("//build_defs:native_dependencies.bzl", "NativeDependencyInfo")

def _native_llvm_dependency_impl(ctx):
    if not ctx.target_platform_has_constraint(ctx.attr._android[platform_common.ConstraintValueInfo]):
        fail("native_llvm_dependency requires an Android target platform")
    if ctx.target_platform_has_constraint(ctx.attr._arm64[platform_common.ConstraintValueInfo]):
        abi = "arm64-v8a"
        backend = "AArch64"
    elif ctx.target_platform_has_constraint(ctx.attr._x86_64[platform_common.ConstraintValueInfo]):
        abi = "x86_64"
        backend = "X86"
    else:
        fail("native LLVM supports only Android arm64-v8a and x86_64")

    compilation = ctx.attr.dependency[CcInfo]
    libraries = {}
    flags = []
    for linker_input in compilation.linking_context.linker_inputs.to_list():
        flags += linker_input.user_link_flags
        for library in linker_input.libraries:
            archive = library.pic_static_library or library.static_library
            if archive == None:
                fail("Android LLVM must supply native static archives: " + str(linker_input.owner))
            libraries[archive.path] = archive
    if not libraries:
        fail("Android LLVM dependency exposes no static archives")

    plan = ctx.actions.declare_file(ctx.label.name + ".inputs.json")
    manifest = ctx.actions.declare_file(ctx.label.name + "-build.json")
    ctx.actions.write(plan, json.encode_indent({
        "schema_version": 1,
        "target": {"abi": abi, "api": 37, "backend": backend},
        "libraries": sorted(libraries.keys()),
        "link_flags": flags,
        "source_manifest": ctx.file.source_manifest.path,
        "source_lock": ctx.file.source_lock.path,
        "host_manifest": ctx.file.host_manifest.path,
        "toolchain_config": ctx.file.toolchain_config.path,
        "ndk_properties": ctx.file.ndk_properties.path,
    }) + "\n")
    args = ctx.actions.args()
    args.add("--plan", plan)
    args.add("--output", manifest)
    ctx.actions.run(
        executable = ctx.executable._recorder,
        tools = [ctx.attr._recorder[DefaultInfo].files_to_run],
        arguments = [args],
        inputs = [plan, ctx.file.source_manifest, ctx.file.source_lock,
                  ctx.file.host_manifest, ctx.file.toolchain_config,
                  ctx.file.ndk_properties] + libraries.values(),
        outputs = [manifest],
        mnemonic = "LlvmNativeProvenance",
        progress_message = "Recording native Bazel LLVM/LLD archives for " + abi,
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
    )
    return [
        compilation,
        DefaultInfo(files = depset([manifest], transitive = [ctx.attr.dependency[DefaultInfo].files])),
        NativeDependencyInfo(
            prefix = None,
            root = manifest.dirname,
            runfiles_root = manifest.short_path.rsplit("/", 1)[0] if "/" in manifest.short_path else ".",
            files = depset([manifest]),
            manifest = manifest.path,
            kind = "llvm",
            platform = "android",
        ),
    ]

native_llvm_dependency = rule(
    implementation = _native_llvm_dependency_impl,
    attrs = {
        "dependency": attr.label(mandatory = True, providers = [CcInfo]),
        "source_manifest": attr.label(mandatory = True, allow_single_file = True),
        "source_lock": attr.label(default = Label("//:third_party/llvm.lock.json"), allow_single_file = True),
        "host_manifest": attr.label(default = Label("@execapp_system_llvm//:llvm-system.json"), allow_single_file = True, cfg = "exec"),
        "toolchain_config": attr.label(default = Label("@android17_toolchain//:native-toolchain.json"), allow_single_file = True),
        "ndk_properties": attr.label(default = Label("@android17_toolchain//:ndk/source.properties"), allow_single_file = True),
        "_recorder": attr.label(default = Label("//:tools/record_llvm_native.py"), executable = True, allow_single_file = True, cfg = "exec"),
        "_android": attr.label(default = Label("@platforms//os:android")),
        "_arm64": attr.label(default = Label("@platforms//cpu:aarch64")),
        "_x86_64": attr.label(default = Label("@platforms//cpu:x86_64")),
    },
    doc = "Expose native LLVM/LLD Bazel targets and their verified source/toolchain provenance.",
)
