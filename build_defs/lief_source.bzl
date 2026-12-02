"""Fetch integrity-pinned LIEF sources; compilation is a separate Bazel action."""

def _lief_source_impl(ctx):
    lock = json.decode(ctx.read(ctx.attr.lock))
    if lock.get("schema_version") != 1 or lock.get("name") != "LIEF":
        fail("Unsupported LIEF source lock")
    archive = lock.get("source_archive")
    if not archive or archive.get("strip_prefix") != "LIEF-" + lock["commit"]:
        fail("LIEF lock must pin an archive for its exact source commit")
    ctx.download_and_extract(
        url = archive["url"],
        sha256 = archive["sha256"],
        stripPrefix = archive["strip_prefix"],
        output = "src",
        type = "tar.gz",
        canonical_id = "LIEF-" + lock["commit"] + "-" + archive["sha256"],
    )
    python = ctx.which("python3")
    if not python:
        fail("python3 is required to verify the pinned LIEF source content tree")
    verified = ctx.execute([
        str(python),
        str(ctx.path(ctx.attr.manifest_tool)),
        "source-manifest",
        "--source-dir", str(ctx.path("src")),
        "--output", str(ctx.path("source.json")),
        "--lock-file", str(ctx.path(ctx.attr.lock)),
    ], timeout = 120)
    if verified.return_code:
        fail("LIEF source verification failed:\n" + verified.stdout + verified.stderr)
    manifest = json.decode(ctx.read("source.json"))
    ctx.file("build_config.bzl", """# Generated from the checked-in dependency lock.
LIEF_CMAKE_OPTIONS = %s
LIEF_BUILD_ENV = %s
LIEF_BUNDLED_ARCHIVES = %s
""" % (
        repr(lock["cmake_options"]),
        repr({"LIEF_VERSION_ENV": lock["version"], "LIEF_COMMIT": lock["commit"], "LIEF_BRANCH": lock["tag"]}),
        repr(lock["bundled_archives"]),
    ))
    # The verified complete list includes hidden files and expanded directory
    # aliases. Explicit labels avoid glob/package-boundary omissions and make
    # every file that CMake can consume a declared build-action input.
    sources = ["src/" + path for path in manifest["files"]]
    exported = ["source.json", "src/CMakeLists.txt", "build_config.bzl"]
    exported += ["src/" + item["path"] for item in lock["bundled_archives"]]
    ctx.file("BUILD.bazel", """package(default_visibility = ["//visibility:public"])
exports_files(%s)
filegroup(
    name = "all_srcs",
    srcs = %s,
)
""" % (repr(exported), repr(sources)))

lief_source = repository_rule(
    implementation = _lief_source_impl,
    attrs = {
        "lock": attr.label(default = Label("//:third_party/lief.lock.json"), allow_single_file = True),
        "manifest_tool": attr.label(default = Label("//:tools/build_lief.py"), allow_single_file = True),
    },
)
