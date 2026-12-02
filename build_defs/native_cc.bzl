"""Expose verified Android installation trees to ordinary rules_cc targets.

The installed archive list is known only after execution. Keep the actual tree
artifact as a declared input and pass its verified members through a response
File; never invent analysis-time File objects for children of that tree.
"""

load("@rules_cc//cc/common:cc_common.bzl", "cc_common")
load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")
load("//build_defs:native_dependencies.bzl", "NativeDependencyInfo")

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

def _native_cc_dependency_impl(ctx):
    dependency = ctx.attr.dependency[NativeDependencyInfo]
    if dependency.platform != "android" or dependency.kind not in ["llvm", "lief"]:
        fail("native_cc_dependency requires an Android LLVM or LIEF installation")
    if dependency.prefix == None or not dependency.prefix.is_directory:
        fail("native_cc_dependency requires the declared installation tree artifact")
    if not ctx.target_platform_has_constraint(ctx.attr._android[platform_common.ConstraintValueInfo]):
        fail("native_cc_dependency must be analyzed for an Android target platform")
    if ctx.target_platform_has_constraint(ctx.attr._arm64[platform_common.ConstraintValueInfo]):
        abi = "arm64-v8a"
    elif ctx.target_platform_has_constraint(ctx.attr._x86_64[platform_common.ConstraintValueInfo]):
        abi = "x86_64"
    else:
        fail("native_cc_dependency supports only Android arm64-v8a and x86_64")

    response = ctx.actions.declare_file(ctx.label.name + ".link.rsp")
    verification = ctx.actions.declare_file(ctx.label.name + ".link.json")
    lock = ctx.file.llvm_lock if dependency.kind == "llvm" else ctx.file.lief_lock
    arguments = ctx.actions.args()
    arguments.add("--kind", dependency.kind)
    arguments.add("--prefix", dependency.root)
    arguments.add("--abi", abi)
    arguments.add("--api", ctx.attr.api)
    arguments.add("--ndk-revision", ctx.attr.ndk_revision)
    arguments.add("--lock-file", lock.path)
    arguments.add("--response", response.path)
    arguments.add("--verification", verification.path)
    # Expand the actual TreeArtifact only at execution time. Its explicit
    # members let the verifier recognize sandbox per-file symlink transport.
    declared_inputs = ctx.actions.args()
    declared_inputs.add_all(dependency.files, expand_directories = True)
    declared_inputs.use_param_file("--declared-inputs=%s", use_always = True)
    declared_inputs.set_param_file_format("multiline")
    ctx.actions.run(
        executable = ctx.executable.writer,
        tools = [ctx.attr.writer[DefaultInfo].files_to_run],
        arguments = [arguments, declared_inputs],
        inputs = depset([lock] + ctx.files.support_files, transitive = [dependency.files]),
        outputs = [response, verification],
        mnemonic = "NativeInstallLinkInputs",
        progress_message = "Verifying %s static link inputs for %s" % (dependency.kind.upper(), abi),
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
    )
    compilation = cc_common.create_compilation_context(
        headers = dependency.files,
        system_includes = depset([dependency.root + "/include"]),
        defines = depset(["LIEF_STATIC"] if dependency.kind == "lief" else []),
    )
    linker_input = cc_common.create_linker_input(
        owner = ctx.label,
        user_link_flags = ["@" + response.path],
        additional_inputs = depset([response], transitive = [dependency.files]),
    )
    return [
        DefaultInfo(files = depset([response, verification], transitive = [dependency.files])),
        CcInfo(
            compilation_context = compilation,
            linking_context = cc_common.create_linking_context(linker_inputs = depset([linker_input])),
        ),
        dependency,
        OutputGroupInfo(
            native_link_response = depset([response]),
            native_link_verification = depset([verification]),
        ),
    ]

native_cc_dependency = rule(
    implementation = _native_cc_dependency_impl,
    attrs = {
        "dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo]),
        "writer": attr.label(default = Label("//:tools/native_link_inputs.py"), executable = True, allow_single_file = True, cfg = "exec"),
        "support_files": attr.label_list(default = [Label("//:tools/build_lief.py")], allow_files = True),
        "llvm_lock": attr.label(default = Label("//:third_party/llvm.lock.json"), allow_single_file = True),
        "lief_lock": attr.label(default = Label("//:third_party/lief.lock.json"), allow_single_file = True),
        "api": attr.int(default = 37, values = [37]),
        "ndk_revision": attr.string(default = "30.0.16248370"),
        "_android": attr.label(default = Label("@platforms//os:android")),
        "_arm64": attr.label(default = Label("@platforms//cpu:aarch64")),
        "_x86_64": attr.label(default = Label("@platforms//cpu:x86_64")),
    },
    doc = "Provide CcInfo for a checksum-verified Android native installation tree.",
)

def _materialized_llvm_install_impl(ctx):
    dependency = ctx.attr.dependency[NativeDependencyInfo]
    if dependency.kind != "llvm" or dependency.platform != "android" or dependency.prefix == None:
        fail("materialized_llvm_install requires a declared Android LLVM installation")
    if not ctx.target_platform_has_constraint(ctx.attr._android[platform_common.ConstraintValueInfo]):
        fail("materialized_llvm_install must be analyzed for an Android target platform")
    if ctx.target_platform_has_constraint(ctx.attr._arm64[platform_common.ConstraintValueInfo]):
        abi = "arm64-v8a"
    elif ctx.target_platform_has_constraint(ctx.attr._x86_64[platform_common.ConstraintValueInfo]):
        abi = "x86_64"
    else:
        fail("materialized_llvm_install supports only Android arm64-v8a and x86_64")
    if not ctx.file.source_anchor.dirname.endswith("/llvm"):
        fail("source_anchor must identify the pinned src/llvm/CMakeLists.txt")
    source_include = ctx.file.source_anchor.dirname + "/include"
    source_headers = [
        file
        for file in ctx.attr.sources[DefaultInfo].files.to_list()
        if file.path.startswith(source_include + "/")
    ]
    if not source_headers:
        fail("the pinned LLVM source repository exposes no declared public headers")

    prefix = ctx.actions.declare_directory(ctx.label.name + "-install")
    verification = ctx.actions.declare_file(ctx.label.name + ".json")
    arguments = ctx.actions.args()
    arguments.add("--input-prefix", dependency.root)
    arguments.add("--output-prefix", prefix.path)
    arguments.add("--source-include-root", source_include)
    arguments.add("--source-manifest", ctx.file.source_manifest)
    arguments.add("--lock-file", ctx.file.lock)
    arguments.add("--abi", abi)
    arguments.add("--api", ctx.attr.api)
    arguments.add("--ndk-revision", ctx.attr.ndk_revision)
    arguments.add("--verification", verification)
    declared_inputs = ctx.actions.args()
    declared_inputs.add_all(dependency.files, expand_directories = True)
    declared_inputs.set_param_file_format("multiline")
    declared_inputs.use_param_file("--declared-inputs=%s", use_always = True)
    declared_sources = ctx.actions.args()
    declared_sources.add_all(source_headers)
    declared_sources.set_param_file_format("multiline")
    declared_sources.use_param_file("--declared-source-inputs=%s", use_always = True)
    ctx.actions.run(
        executable = ctx.executable.materializer,
        tools = [ctx.attr.materializer[DefaultInfo].files_to_run],
        arguments = [arguments, declared_inputs, declared_sources],
        inputs = depset(
            [ctx.file.source_anchor, ctx.file.source_manifest, ctx.file.lock] +
            ctx.files.support_files + source_headers,
            transitive = [dependency.files],
        ),
        outputs = [prefix, verification],
        mnemonic = "LlvmMaterializeInstall",
        progress_message = "Materializing a portable pinned LLVM installation for " + abi,
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
        execution_requirements = {"no-remote-exec": "1"},
    )
    return [
        DefaultInfo(files = depset([prefix, verification]), runfiles = ctx.runfiles(files = [prefix, verification])),
        NativeDependencyInfo(
            prefix = prefix,
            root = prefix.path,
            runfiles_root = prefix.short_path,
            files = depset([prefix]),
            manifest = prefix.path + "/llvm-build.json",
            kind = "llvm",
            platform = "android",
        ),
        OutputGroupInfo(native_install_verification = depset([verification])),
    ]

materialized_llvm_install = rule(
    implementation = _materialized_llvm_install_impl,
    attrs = {
        "dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo]),
        "sources": attr.label(default = Label("@execapp_llvm_source//:all_srcs")),
        "source_anchor": attr.label(default = Label("@execapp_llvm_source//:src/llvm/CMakeLists.txt"), allow_single_file = True),
        "source_manifest": attr.label(default = Label("@execapp_llvm_source//:source.json"), allow_single_file = True),
        "lock": attr.label(default = Label("//:third_party/llvm.lock.json"), allow_single_file = True),
        "materializer": attr.label(default = Label("//:tools/materialize_native_install.py"), executable = True, allow_single_file = True, cfg = "exec"),
        "support_files": attr.label_list(default = [Label("//:tools/native_link_inputs.py"), Label("//:tools/build_lief.py")], allow_files = True),
        "api": attr.int(default = 37, values = [37]),
        "ndk_revision": attr.string(default = "30.0.16248370"),
        "_android": attr.label(default = Label("@platforms//os:android")),
        "_arm64": attr.label(default = Label("@platforms//cpu:aarch64")),
        "_x86_64": attr.label(default = Label("@platforms//cpu:x86_64")),
    },
    doc = "Materialize LLVM source-header links into a separately cached, self-contained install tree.",
)
