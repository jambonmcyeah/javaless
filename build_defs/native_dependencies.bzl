"""Cached CMake installations used as explicit native build dependencies.

Source repositories expose filegroups rather than undeclared absolute source
paths. Each action installs into a tree artifact consumed by subsequent actions;
its temporary build directory is an implementation detail of the builder.
"""

load("@rules_foreign_cc//foreign_cc:providers.bzl", "ForeignCcDepsInfo")

NativeDependencyInfo = provider(
    doc = "A complete, cached native dependency installation.",
    fields = {
        "prefix": "Tree artifact containing the installed headers, tools, and libraries.",
        "root": "Execution path of the installation root.",
        "runfiles_root": "Installation root relative to the test workspace runfiles directory.",
        "files": "Depset of all declared installation files or its tree artifact.",
        "manifest": "Execution path of the build manifest inside prefix.",
        "kind": "Dependency name: llvm or lief.",
        "platform": "Build platform: host or android.",
    },
)

def _source_root(ctx):
    directory = ctx.file.source_anchor.dirname
    if not directory.endswith("/llvm"):
        fail("LLVM source_anchor must name src/llvm/CMakeLists.txt")
    return directory[:-len("/llvm")]

def _build_native_dependency(ctx, android):
    prefix = ctx.actions.declare_directory(ctx.label.name + "-install")
    args = ctx.actions.args()
    args.add("bazel-build")
    args.add("--source-root", _source_root(ctx))
    args.add("--source-manifest", ctx.file.source_manifest.path)
    args.add("--lock-file", ctx.file.lock.path)
    args.add("--output-dir", prefix.path)

    direct_inputs = [ctx.file.source_anchor, ctx.file.source_manifest, ctx.file.lock]
    direct_inputs += ctx.files.support_files
    if android:
        args.add("--toolchain-config", ctx.file.toolchain_config.path)
        direct_inputs += [ctx.file.toolchain_config]
        direct_inputs += ctx.files.toolchain_files
        host = ctx.attr.host_tools[NativeDependencyInfo]
        if host.kind != "llvm" or host.platform != "host":
            fail("host_tools must provide a host LLVM installation")
        args.add("--host-tools-prefix", host.root)
        direct_inputs += host.files.to_list()

    platform = "android" if android else "host"
    ctx.actions.run(
        executable = ctx.executable.builder,
        tools = [ctx.attr.builder[DefaultInfo].files_to_run],
        arguments = [args],
        inputs = depset(direct_inputs, transitive = [ctx.attr.sources[DefaultInfo].files]),
        outputs = [prefix],
        mnemonic = "Llvm" + ("Android" if android else "Host") + "Dependency",
        progress_message = "Building cached %s installation for %s" % (ctx.attr.kind.upper(), platform),
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
        # Host CMake and the configured local SDK/NDK prevent remote execution.
        # This deliberately permits both local and remote action-cache reuse.
        execution_requirements = {"no-remote-exec": "1"},
    )
    return [
        DefaultInfo(files = depset([prefix]), runfiles = ctx.runfiles(files = [prefix])),
        NativeDependencyInfo(
            prefix = prefix,
            root = prefix.path,
            runfiles_root = prefix.short_path,
            files = depset([prefix]),
            manifest = prefix.path + "/" + ctx.attr.kind + "-build.json",
            kind = ctx.attr.kind,
            platform = platform,
        ),
    ]

def _native_host_dependency_impl(ctx):
    return _build_native_dependency(ctx, False)

def _native_android_dependency_impl(ctx):
    return _build_native_dependency(ctx, True)

def _common_attrs():
    return {
        "kind": attr.string(default = "llvm", values = ["llvm"]),
        "sources": attr.label(mandatory = True, doc = "Filegroup declaring the complete dependency source tree."),
        "source_anchor": attr.label(mandatory = True, allow_single_file = ["CMakeLists.txt"]),
        "source_manifest": attr.label(mandatory = True, allow_single_file = True),
        "lock": attr.label(mandatory = True, allow_single_file = True),
        "builder": attr.label(mandatory = True, executable = True, allow_single_file = True, cfg = "exec"),
        "support_files": attr.label_list(allow_files = True, doc = "Imported Python modules and CMake wrapper sources used by builder."),
    }

native_host_dependency = rule(
    implementation = _native_host_dependency_impl,
    attrs = _common_attrs(),
    doc = "Build and cache a host LLVM installation without an Android SDK dependency.",
)

def _system_llvm_dependency_impl(ctx):
    files = depset(ctx.files.files + [ctx.file.manifest])
    return [
        DefaultInfo(files = files, runfiles = ctx.runfiles(transitive_files = files)),
        NativeDependencyInfo(
            prefix = None,
            root = ctx.file.manifest.dirname,
            runfiles_root = ctx.file.manifest.short_path[:-len("/llvm-system.json")],
            files = files,
            manifest = ctx.file.manifest.path,
            kind = "llvm",
            platform = "host",
        ),
    ]

system_llvm_dependency = rule(
    implementation = _system_llvm_dependency_impl,
    attrs = {
        "files": attr.label(default = Label("@execapp_system_llvm//:files")),
        "manifest": attr.label(default = Label("@execapp_system_llvm//:llvm-system.json"), allow_single_file = True),
    },
    doc = "Use the installed host LLVM shared library and tools without compiling LLVM.",
)

_android_attrs = _common_attrs()
_android_attrs.update({
    "host_tools": attr.label(mandatory = True, providers = [NativeDependencyInfo], cfg = "exec"),
    "toolchain_config": attr.label(default = Label("@android17_toolchain//:native-toolchain.json"), allow_single_file = True),
    "toolchain_files": attr.label(default = Label("@android17_toolchain//:native_dependency_files")),
})

native_android_dependency = rule(
    implementation = _native_android_dependency_impl,
    attrs = _android_attrs,
    doc = "Cross-build and cache a native installation using the configured Android NDK.",
)

def _native_foreign_install_impl(ctx):
    artifacts = ctx.attr.dependency[ForeignCcDepsInfo].artifacts.to_list()
    if len(artifacts) != 1:
        fail("LIEF finalization requires exactly one foreign_cc installation, without transitive foreign artifacts")
    original = artifacts[0].gen_dir
    if not original.is_directory:
        fail("foreign_cc did not provide a complete installation directory")
    prefix = ctx.actions.declare_directory(ctx.label.name + "-install")
    args = ctx.actions.args()
    args.add("finalize-install")
    args.add("--install-dir", original.path)
    args.add("--source-manifest", ctx.file.source_manifest.path)
    args.add("--lock-file", ctx.file.lock.path)
    args.add("--output-dir", prefix.path)
    direct_inputs = [original, ctx.file.source_manifest, ctx.file.lock] + ctx.files.support_files
    if ctx.attr.platform == "android":
        if not ctx.file.toolchain_config or not ctx.attr.toolchain_files:
            fail("Android LIEF finalization requires declared toolchain_config and toolchain_files")
        args.add("--toolchain-config", ctx.file.toolchain_config.path)
        direct_inputs += [ctx.file.toolchain_config] + ctx.files.toolchain_files
    elif ctx.file.toolchain_config or ctx.attr.toolchain_files:
        fail("Host LIEF finalization must not depend on an Android toolchain")
    ctx.actions.run(
        executable = ctx.executable.finalizer,
        tools = [ctx.attr.finalizer[DefaultInfo].files_to_run],
        arguments = [args],
        inputs = depset(direct_inputs),
        outputs = [prefix],
        mnemonic = "LiefInstallManifest",
        progress_message = "Recording pinned LIEF provenance for %s" % ctx.attr.platform,
        use_default_shell_env = True,
        env = {"PYTHONDONTWRITEBYTECODE": "1"},
        execution_requirements = {"no-remote-exec": "1"},
    )
    return [
        DefaultInfo(files = depset([prefix]), runfiles = ctx.runfiles(files = [prefix])),
        NativeDependencyInfo(
            prefix = prefix,
            root = prefix.path,
            runfiles_root = prefix.short_path,
            files = depset([prefix]),
            manifest = prefix.path + "/lief-build.json",
            kind = "lief",
            platform = ctx.attr.platform,
        ),
    ]

native_foreign_install = rule(
    implementation = _native_foreign_install_impl,
    attrs = {
        "dependency": attr.label(mandatory = True, providers = [ForeignCcDepsInfo]),
        "platform": attr.string(mandatory = True, values = ["host", "android"]),
        "source_manifest": attr.label(mandatory = True, allow_single_file = True),
        "lock": attr.label(mandatory = True, allow_single_file = True),
        "finalizer": attr.label(mandatory = True, executable = True, allow_single_file = True, cfg = "exec"),
        "support_files": attr.label_list(allow_files = True),
        "toolchain_config": attr.label(allow_single_file = True),
        "toolchain_files": attr.label(),
    },
    doc = "Adapt a complete rules_foreign_cc LIEF installation and add its pinned provenance manifest.",
)
