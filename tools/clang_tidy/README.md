# Optional clang-tidy policy checks

`policy.yaml` uses clang-tidy's own **experimental query-based custom checks**.
Its configuration format and matcher names were checked against the official
[LLVM 22.1 custom-check documentation](https://releases.llvm.org/22.1.0/tools/clang/tools/extra/docs/clang-tidy/QueryBasedCustomChecks.html)
and [22.1 matcher reference](https://releases.llvm.org/22.1.0/tools/clang/docs/LibASTMatchersReference.html).
It has **not been executed in this workspace**: no clang-tidy executable or
Clang C++ development headers are installed. It is not a CI gate.

With an independently installed, matching clang-tidy 22.1, opt in explicitly
from the repository root for a new or touched project-owned translation unit:

```sh
clang-tidy-22 --experimental-custom-checks \
  --config-file=tools/clang_tidy/policy.yaml \
  -p path/to/compile-database path/to/changed.cpp
```

Use the file's real compilation database, including its target and generated
header paths. The optional lint version does not change the LLVM/LLD versions
used to build the app. Nothing here installs a tool, builds a plugin, or adds
another checker framework. The experimental interface may change; other
clang-tidy versions need separate validation.

The two warning-only checks cover function declarations without a proven
non-throwing exception specification and explicit throw expressions. They
inspect the named main file, including macro expansions there; included headers
are outside this deliberately narrow invocation. Select project-owned files
yourself, excluding upstream code and generated bindings. Implicit functions,
deleted functions, and template instantiations are excluded from the function
query. This is a semantic exception-specification check, so an implicitly
non-throwing special member does not need a literal keyword to satisfy it.

These checks do not classify recoverable failures, validate `std::expected`
usage, determine whether a third-party exception should be recovered, or enforce
the `try`/`catch` review rule. They do not automatically fix code or distinguish
new lines from legacy lines. Review findings only as the relevant code is
touched, following [the code standards](../../docs/CODE_STANDARDS.md).
