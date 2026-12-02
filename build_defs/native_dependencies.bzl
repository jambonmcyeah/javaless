"""Native dependency provenance and the installed host LLVM toolchain."""

NativeDependencyInfo = provider(
    doc = "Declared native dependency inputs and their provenance.",
    fields = {
        "prefix": "Tree artifact containing the installed headers, tools, and libraries.",
        "root": "Execution path of the installation root.",
        "runfiles_root": "Installation root relative to the test workspace runfiles directory.",
        "files": "Depset of all declared installation files or its tree artifact.",
        "manifest": "Execution path of the build provenance manifest.",
        "kind": "Dependency name: llvm or aosp_dex.",
        "platform": "Build platform: host or android.",
    },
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
