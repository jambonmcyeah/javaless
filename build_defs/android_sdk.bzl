"""Native-only Android actions backed by the official rules_android SDK.

android_binary always enters its Java/resource-class and DEX processors. This
project instead uses AndroidSdkInfo directly: NDK AIDL is a C++ dependency, and
the native APK packager preserves a DSO plus a separately executable PIE without
introducing Java bytecode. SDK tools and their runtime files remain declared
Bazel tools, rather than paths discovered inside a monolithic build script.
"""

load("@rules_cc//cc/common:cc_common.bzl", "cc_common")
load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")
load(":native_dependencies.bzl", "NativeDependencyInfo")

_ANDROID_SDK_TOOLCHAIN_TYPE = "@rules_android//toolchains/android_sdk:toolchain_type"

NativeAidlInfo = provider(
    doc = "An interface's explicitly declared native AIDL outputs.",
    fields = {
        "sources": "List of generated C++ implementation files.",
        "headers": "List of generated I/Bn/Bp interface headers.",
        "source_root": "Execution path of the generated source root.",
        "include_root": "Execution path of the generated include root.",
    },
)

def _android_sdk(ctx):
    return ctx.toolchains[_ANDROID_SDK_TOOLCHAIN_TYPE].android_sdk_info

def _native_aidl_impl(ctx, language, is_interface):
    source = ctx.file.src
    import_root = ctx.attr.import_root.rstrip("/")
    if not import_root or import_root.startswith("/") or ".." in import_root.split("/"):
        fail("import_root must be a repository-relative AIDL package root")
    prefix = import_root + "/"
    if not source.path.startswith(prefix):
        fail("src must be beneath import_root: " + source.path)
    relative = source.path[len(prefix):]
    package_path, _, interface_file = relative.rpartition("/")
    interface = interface_file[:-len(".aidl")]
    if not package_path or not interface:
        fail("native AIDL sources must have a package")
    if is_interface and (len(interface) < 2 or not interface.startswith("I")):
        fail("native AIDL interface names must begin with I")

    source_root = ctx.label.name + "/src"
    include_root = ctx.label.name + "/include"
    header_package = ("aidl/" if language == "ndk" else "") + package_path
    proxy_name = interface[1:] if is_interface else interface
    cpp = ctx.actions.declare_file(source_root + "/" + package_path + "/" + interface + ".cpp")
    headers = [
        ctx.actions.declare_file(include_root + "/" + header_package + "/" + name + ".h")
        for name in [interface, "Bn" + proxy_name, "Bp" + proxy_name]
    ]
    source_root_path = cpp.path[:-len(package_path + "/" + interface + ".cpp")].rstrip("/")
    include_root_path = headers[0].path[:-len(header_package + "/" + interface + ".h")].rstrip("/")
    sdk = _android_sdk(ctx)
    args = ctx.actions.args()
    args.add("--lang=" + language)
    if language == "cpp":
        args.add("--structured")
        args.add("--min_sdk_version=" + str(ctx.attr.min_sdk_version))
        args.add("--omit_invocation")
    args.add("-I" + import_root)
    args.add("-h", include_root_path)
    args.add("-o", source_root_path)
    args.add(source)
    ctx.actions.run(
        executable = sdk.aidl,
        arguments = [args],
        inputs = depset([source] + ctx.files.imports),
        outputs = [cpp] + headers,
        mnemonic = "AndroidNdkAidl" if language == "ndk" else "AndroidCppAidl",
        progress_message = "Generating native Binder interface " + relative,
        toolchain = _ANDROID_SDK_TOOLCHAIN_TYPE,
    )
    return [
        DefaultInfo(files = depset([cpp])),
        CcInfo(compilation_context = cc_common.create_compilation_context(
            headers = depset(headers),
            includes = depset([include_root_path]),
        )),
        NativeAidlInfo(
            sources = [cpp],
            headers = headers,
            source_root = source_root_path,
            include_root = include_root_path,
        ),
        OutputGroupInfo(
            sources = depset([cpp]),
            headers = depset(headers),
            all_files = depset([cpp] + headers),
        ),
    ]

def _ndk_aidl_impl(ctx):
    return _native_aidl_impl(ctx, "ndk", True)

def _cpp_aidl_impl(ctx):
    return _native_aidl_impl(ctx, "cpp", ctx.attr.interface)

ndk_aidl = rule(
    implementation = _ndk_aidl_impl,
    attrs = {
        "src": attr.label(mandatory = True, allow_single_file = [".aidl"]),
        "import_root": attr.string(mandatory = True),
        "imports": attr.label_list(allow_files = [".aidl"]),
    },
    provides = [CcInfo, NativeAidlInfo],
    toolchains = [_ANDROID_SDK_TOOLCHAIN_TYPE],
    doc = "Generate one C++ Binder interface; use this target in cc_library srcs and deps.",
)

cpp_aidl = rule(
    implementation = _cpp_aidl_impl,
    attrs = {
        "src": attr.label(mandatory = True, allow_single_file = [".aidl"]),
        "import_root": attr.string(mandatory = True),
        "imports": attr.label_list(allow_files = [".aidl"]),
        "interface": attr.bool(default = True),
        "min_sdk_version": attr.int(default = 37),
    },
    provides = [CcInfo, NativeAidlInfo],
    toolchains = [_ANDROID_SDK_TOOLCHAIN_TYPE],
    doc = "Generate structured C++ libbinder bindings with the configured Android SDK AIDL tool.",
)

def _single_file(target, description):
    files = target[DefaultInfo].files.to_list()
    if len(files) != 1:
        fail(description + " must provide exactly one file")
    return files[0]

def _package_action(ctx, args, inputs, outputs, mnemonic, progress, tools = []):
    ctx.actions.run(
        executable = ctx.executable._packer,
        arguments = [args],
        inputs = depset(ctx.files._support_files, transitive = [inputs]),
        outputs = outputs,
        tools = [ctx.attr._packer[DefaultInfo].files_to_run] + tools,
        mnemonic = mnemonic,
        progress_message = progress,
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
        # The project currently uses the host Python interpreter for build
        # scripts. Inputs and outputs still participate in the action cache.
        execution_requirements = {"no-remote-exec": "1"},
    )

def _native_apks_impl(ctx):
    sdk = _android_sdk(ctx)
    native_files = {
        "libbootstrap.so": ctx.file.bootstrap,
        "libnative_app.so": ctx.file.runtime,
    }
    aidl_files = {}
    for target in ctx.attr.aidl:
        generated = target[NativeAidlInfo]
        for prefix, root, files in [
            ("src/", generated.source_root, generated.sources),
            ("include/", generated.include_root, generated.headers),
        ]:
            for file in files:
                name = prefix + file.path[len(root) + 1:]
                if name in aidl_files:
                    fail("Duplicate generated AIDL archive entry: " + name)
                aidl_files[name] = file
    license_files = {}
    for target, name in ctx.attr.licenses.items():
        if name in license_files:
            fail("Duplicate license archive entry: " + name)
        license_files[name] = _single_file(target, "License " + name)

    dependency_manifests = {}
    dependency_files = []
    for kind, target in [("aosp_dex", ctx.attr.dex_dependency),
                         ("aosp_binder", ctx.attr.binder_dependency),
                         ("llvm", ctx.attr.llvm_dependency)]:
        if target == None:
            continue
        dependency = target[NativeDependencyInfo]
        if dependency.kind != kind or dependency.platform != "android":
            fail(kind + " must be the Android native dependency")
        dependency_manifests[kind] = dependency.manifest
        dependency_files.append(dependency.files)

    recipe = ctx.actions.declare_file(ctx.label.name + "/packaging.json")
    ctx.actions.write(recipe, json.encode_indent({
        "schema_version": 1,
        "application_id": ctx.attr.application_id,
        "abi": ctx.attr.abi,
        "android_jar": sdk.android_jar.path,
        "configured_android_jar": ctx.file._configured_android_jar.path,
        "build_tools_version": sdk.build_tools_version,
        "toolchain_config": ctx.file.signing_config.path,
        "native_libraries": {name: file.path for name, file in native_files.items()},
        "generated_aidl": {name: file.path for name, file in aidl_files.items()},
        "licenses": {name: file.path for name, file in license_files.items()},
        "dependencies": dependency_manifests,
        "reflection_start_seq": ctx.attr.reflection_start_seq,
        "wire_feature_flags": {
            "toolkit_frame_rate_fields": bool(ctx.attr.toolkit_frame_rate_fields),
            "use_client_surface": bool(ctx.attr.client_surfaces),
            "intent_creator_token_field": bool(ctx.attr.intent_creator_token_field),
        },
    }) + "\n")
    audit = ctx.actions.declare_file(ctx.label.name + "/native-audit.json")
    args = ctx.actions.args()
    args.add("audit")
    args.add("--recipe", recipe)
    args.add("--readelf", ctx.file.readelf)
    args.add("--output", audit)
    _package_action(
        ctx,
        args,
        depset(
            [recipe, ctx.file.signing_config, sdk.android_jar, ctx.file._configured_android_jar] + native_files.values(),
            transitive = dependency_files,
        ),
        [audit],
        "AndroidNativeAudit",
        "Verifying native ABI, post-exec compiler isolation, and SDK provenance",
        tools = [ctx.file.readelf] + ctx.files.readelf_files,
    )

    signed_apks = []
    signing_reports = []
    for variant, debuggable in [("debug", True), ("release", False)]:
        directory = ctx.label.name + "/" + variant + "/"
        manifest = ctx.actions.declare_file(directory + "AndroidManifest.xml")
        resources = ctx.actions.declare_file(directory + "resources.apk")
        assembled = ctx.actions.declare_file(directory + "assembled.apk")
        aligned = ctx.actions.declare_file(directory + "aligned.apk")
        signed = ctx.actions.declare_file(directory + "signed.apk")
        signing_report = ctx.actions.declare_file(directory + "signing.json")
        ctx.actions.expand_template(
            template = ctx.file.manifest,
            output = manifest,
            substitutions = {
                "@APPLICATION_ID@": ctx.attr.application_id,
                "@DEBUGGABLE@": "true" if debuggable else "false",
                "@REFLECTION_START_SEQ@": "true" if ctx.attr.reflection_start_seq else "false",
            },
        )
        args = ctx.actions.args()
        args.add("link")
        args.add("--manifest", manifest)
        args.add("-I", sdk.android_jar)
        args.add("--min-sdk-version", "37")
        args.add("--target-sdk-version", "37")
        args.add("-o", resources)
        ctx.actions.run(
            executable = sdk.aapt2,
            arguments = [args],
            inputs = [manifest, sdk.android_jar],
            outputs = [resources],
            mnemonic = "AndroidNativeResources",
            progress_message = "Linking " + variant + " manifest with the official Android SDK",
            toolchain = _ANDROID_SDK_TOOLCHAIN_TYPE,
        )
        args = ctx.actions.args()
        args.add("assemble")
        args.add("--recipe", recipe)
        args.add("--audit", audit)
        args.add("--resources-apk", resources)
        args.add("--output", assembled)
        _package_action(
            ctx,
            args,
            depset([recipe, audit, resources] + native_files.values() + license_files.values()),
            [assembled],
            "AndroidNativeAssemble",
            "Assembling " + variant + " APK with its two native ELF payloads",
        )
        args = ctx.actions.args()
        args.add_all(["-f", "-P", "16", "4"])
        args.add(assembled)
        args.add(aligned)
        ctx.actions.run(
            executable = sdk.zip_align,
            arguments = [args],
            inputs = [assembled],
            outputs = [aligned],
            mnemonic = "AndroidNativeAlign",
            progress_message = "Aligning " + variant + " APK for 16 KiB pages",
            toolchain = _ANDROID_SDK_TOOLCHAIN_TYPE,
        )
        args = ctx.actions.args()
        args.add("sign")
        args.add("--config", ctx.file.signing_config)
        args.add("--development-keystore", ctx.file._development_keystore)
        args.add("--input", aligned)
        args.add("--output", signed)
        args.add("--signing-report", signing_report)
        args.add("--apksigner", sdk.apk_signer.executable)
        _package_action(
            ctx,
            args,
            depset([aligned, ctx.file.signing_config, ctx.file._development_keystore] + ctx.files.signing_files),
            [signed, signing_report],
            "AndroidNativeSign",
            "Signing " + variant + " native APK",
            tools = [sdk.apk_signer],
        )
        signed_apks.append(signed)
        signing_reports.append(signing_report)

    args = ctx.actions.args()
    args.add("verify")
    args.add("--recipe", recipe)
    args.add("--audit", audit)
    args.add("--debug-apk", signed_apks[0])
    args.add("--release-apk", signed_apks[1])
    args.add("--debug-output", ctx.outputs.debug_apk)
    args.add("--release-output", ctx.outputs.release_apk)
    args.add("--generated-aidl", ctx.outputs.generated_aidl)
    args.add("--native-libraries", ctx.outputs.native_libraries)
    args.add("--output", ctx.outputs.build_report)
    args.add_all("--signing-reports", signing_reports)
    args.add("--aapt2", sdk.aapt2.executable)
    args.add("--zipalign", sdk.zip_align.executable)
    args.add("--apksigner", sdk.apk_signer.executable)
    outputs = [ctx.outputs.debug_apk, ctx.outputs.release_apk, ctx.outputs.build_report,
               ctx.outputs.generated_aidl, ctx.outputs.native_libraries]
    _package_action(
        ctx,
        args,
        depset([recipe, audit] + signed_apks + signing_reports + native_files.values() + aidl_files.values()),
        outputs,
        "AndroidNativeVerify",
        "Verifying signed native APKs and publishing build reports",
        tools = [sdk.aapt2, sdk.zip_align, sdk.apk_signer],
    )
    return [DefaultInfo(files = depset(outputs))]

native_apks = rule(
    implementation = _native_apks_impl,
    attrs = {
        "bootstrap": attr.label(mandatory = True, allow_single_file = True),
        "runtime": attr.label(mandatory = True, allow_single_file = True),
        "aidl": attr.label_list(providers = [NativeAidlInfo]),
        "manifest": attr.label(mandatory = True, allow_single_file = True),
        "licenses": attr.label_keyed_string_dict(mandatory = True, allow_files = True),
        "dex_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo]),
        "binder_dependency": attr.label(providers = [NativeDependencyInfo]),
        "llvm_dependency": attr.label(mandatory = True, providers = [NativeDependencyInfo]),
        "application_id": attr.string(default = "dev.execapp"),
        "abi": attr.string(default = "arm64-v8a", values = ["arm64-v8a", "x86_64"]),
        "reflection_start_seq": attr.bool(default = False),
        "toolkit_frame_rate_fields": attr.int(default = 1, values = [0, 1]),
        "client_surfaces": attr.int(default = 1, values = [0, 1]),
        "intent_creator_token_field": attr.int(default = 1, values = [0, 1]),
        "readelf": attr.label(default = Label("@android17_toolchain//:readelf"), allow_single_file = True, cfg = "exec"),
        "readelf_files": attr.label(default = Label("@android17_toolchain//:readelf_files"), cfg = "exec"),
        "signing_config": attr.label(default = Label("@android17_toolchain//:toolchain.json"), allow_single_file = True),
        "signing_files": attr.label(default = Label("@android17_toolchain//:signing_files")),
        "_configured_android_jar": attr.label(default = Label("@android17_toolchain//:android_jar"), allow_single_file = True),
        "_development_keystore": attr.label(default = Label("@rules_android//tools/android:debug_keystore"), allow_single_file = True, cfg = "exec"),
        "_packer": attr.label(default = Label("//:tools/package_native_apk.py"), executable = True, allow_single_file = True, cfg = "exec"),
        "_support_files": attr.label_list(default = [Label("//:tools/apk_common.py")], allow_files = True),
    },
    outputs = {
        "debug_apk": "%{name}-debug.apk",
        "release_apk": "%{name}-release.apk",
        "build_report": "%{name}-build-report.json",
        "generated_aidl": "%{name}-generated-aidl.zip",
        "native_libraries": "%{name}-native-libraries.zip",
    },
    toolchains = [_ANDROID_SDK_TOOLCHAIN_TYPE],
    doc = "Package two Bazel-built native ELFs using the official SDK, with no Java/DEX pipeline.",
)
