# Superseded structural-reference evidence

This records the structural `ref<T>` proposal before the user selected ordinary
reference views plus `owned<T>`. It is historical evidence, not the selected API.

The source includes `tests/ref_test.cpp` from this checkpoint. Compile from the
repository root with the pinned NDK Clang using `-Iinclude -I. -std=c++2c -O2
-Wall -Wextra -Werror -Wignored-attributes -pedantic -S` and either
`--target=aarch64-linux-android37` or `--target=x86_64-linux-android37`.

The report preserves the actual result: 31 of 34 original instruction comparisons
match exactly (14/17 ARM64, 17/17 x86-64). The three ARM64 differences are retained
in the report and assembly; none is reclassified as a pass. They involve boxed
identity consumers retaining a tail call that scalar identity calls optimize away,
plus an integer upper-bit normalization. No universal scalar-ABI equivalence was
claimed. The separate hardware integration result was 34/34 and is a different
probe, not a replacement for these comparisons.
