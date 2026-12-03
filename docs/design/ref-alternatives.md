# Reference design comparison: compiled findings

No production redesign beyond the token candidate was performed. Candidate
`d9d9947` on `fix/ref-construction-token` has 51 passing runtime checks plus
compile-time checks. The protocol remains undecided pending user review. The following shared-base example is a separate
prototype for choosing the API, not an implementation claim for the PR.

## 1. Current token protocol

A leaf owner retains its ordinary resource constructor, move operations and
destructor. It adds the following declarations inside the class:

```cpp
static constexpr bool enable_resource_ref = true;

explicit TokenOwner(jl::borrowed<TokenOwner> source) noexcept
    : native_(source(&TokenOwner::native_)) {}
```

The public token constructor does not let a caller manufacture an owner facade:
only `ref` can create a token. The token itself cannot be default-constructed,
aggregate-initialized, constructed from an owner, or `bit_cast` from raw bits.
Its member selector copies a scalar identity or returns another construction
token for an eligible nested owner. It never exports a naked borrowed owner.

The frontend currently adds its own conditional declarations:

```cpp
template<class B>
class [[clang::trivial_abi]] Frontend final {
public:
    static constexpr bool enable_resource_ref = jl::ResourceReferenceOwner<B>;

    explicit Frontend(jl::borrowed<Frontend> source) noexcept
        requires jl::ResourceReferenceOwner<B>
        : backend_(source(&Frontend::backend_)) {}

    // Existing normal constructors, operations, move and cleanup declarations.

private:
    B backend_;
};
```

This is the directly compiled `reference_test::Frontend` shape. Resource and
ordinary backends share one frontend definition. An ordinary backend disables
the token constructor and uses a genuine reference to the frontend owner.

## 2. Shared storage base prototype

The same leaf owner works unchanged. The frontend inherits storage and its
conditional borrowing constructor instead of repeating borrowing metadata:

```cpp
template<class Component>
class WrappedFrontend final
    : public WrappedOwner<WrappedFrontend<Component>, Component> {
    using Base = WrappedOwner<WrappedFrontend, Component>;

public:
    using Base::Base;

    template<class Value>
        requires std::constructible_from<Component, Value>
    explicit WrappedFrontend(Value value) noexcept
        : Base(std::in_place, value) {}

    [[nodiscard]] int value() const noexcept {
        return this->backend_.value();
    }

    void set_value(int value) const noexcept {
        this->backend_.set_value(value);
    }
};
```

The common implementation is:

```cpp
template<class Derived, class Component>
class [[clang::trivial_abi]] WrappedOwner {
public:
    static constexpr bool enable_resource_ref = jl::ResourceReferenceOwner<Component>;

    explicit WrappedOwner(jl::borrowed<Derived> source) noexcept
        requires jl::ResourceReferenceOwner<Component>
        : backend_(source(static_cast<Component Derived::*>(&WrappedOwner::backend_))) {}

protected:
    template<class... Args>
        requires std::constructible_from<Component, Args...>
    explicit WrappedOwner(std::in_place_t, Args&&... args) noexcept
        : backend_(std::forward<Args>(args)...) {}

    explicit WrappedOwner(Component&& component) noexcept
        : backend_(std::move(component)) {}

    WrappedOwner(const WrappedOwner&) noexcept = delete;
    WrappedOwner& operator=(const WrappedOwner&) noexcept = delete;
    WrappedOwner(WrappedOwner&&) noexcept = default;
    WrappedOwner& operator=(WrappedOwner&&) noexcept = default;
    ~WrappedOwner() noexcept = default;

    Component backend_;
};
```

The `Component&&` adoption constructor and special members are protected:
inheriting constructors does not make those constructors callable by a frontend
consumer, and a consumer cannot construct or destroy a sliced storage base.
The frontend's normal creation API still has to be implemented; only its
borrowing-specific declarations move into the common base. For the SDK provider
design, `Component` would be `typename T::HardwareBuffer`.

Consumer use remains identical:

```cpp
int native = 7;
WrappedFrontend<reference_test::TokenOwner> resource(&native);
jl::ref resource_ref = resource;              // contains a scalar facade

WrappedFrontend<reference_test::CompositeData> ordinary(19);
jl::ref ordinary_ref = ordinary;              // contains actual frontend&
jl::ref copied = ordinary_ref;                // same original owner
jl::ref<const decltype(ordinary)> read_only = ordinary_ref;
```

### ABI detail discovered by the prototype

Annotate the storage base with `[[clang::trivial_abi]]`, and omit an unconditional
annotation on the derived frontend. In Clang 21, the resource derived type then
inherits an effective trivial ABI while the ordinary composite derived type
remains nontrivially relocatable. An unconditional attribute on the derived
frontend also marks that ordinary instantiation trivially relocatable in this
experiment, so it must not be used for a generic inherited wrapper that may
contain state requiring its normal move operations.

The compact standalone source is
[`examples/shared_ref_storage.cpp`](examples/shared_ref_storage.cpp).

### Checks actually run

- Host Clang 21, C++23, `-O2 -Wall -Wextra -Werror -Wignored-attributes -pedantic`.
- Native ownership counters: borrowing, copying, moving and const-converting
  refs perform zero owner moves and zero releases; the real owner releases once.
- Ordinary composite backend: all copies/moves/const views retain the real
  frontend address, execute no backend moves/destructors during borrowing, and
  preserve normal backend destruction when its real owner dies.
- Compile-time checks: standard layout, effective resource trivial ABI, ordinary
  nontrivial relocation, private adoption access, pointer-sized ref storage,
  no public owner copy, and valid inherited public token construction.
- Actual Android target assembly, `--target=aarch64-linux-android37` and
  `--target=x86_64-linux-android37`, with `-O2`.

| Operation | ARM64 result | x86-64 result |
| --- | --- | --- |
| Resource frontend ref read vs raw native pointer read | Both `ldr w0, [x0]; ret` | Both `movl (%rdi), %eax; retq` |
| Ordinary scalar frontend ref vs actual frontend reference | Both one value load | Both one value load |
| Ordinary composite frontend ref vs actual frontend reference | Both load owning pointer, then value | Both load owning pointer, then value |
| Construct resource ref at call site vs raw pointer holder | Both one native-pointer load + tail call | Both one native-pointer load + tail call |
| Construct ordinary ref at call site vs actual reference | Both direct tail call | Both direct tail call |

These are source-level and generated-code checks, not Android device execution.
The prototype assumes the derived frontend adds no independent owning state;
extra state requires a separate ownership review and may disable the facade
representation. The semantic borrowing promise remains an audit requirement.

## Exact aggregate SingleField probe

[`examples/aggregate_arity.cpp`](examples/aggregate_arity.cpp) compiles the user's supplied concept and alias,
using a declared `any::operator T() const noexcept` conversion.

| Type | Probe result | What it means |
| --- | --- | --- |
| `struct { int* pointer; }` | Accepted, member type is `int*` | Simple aggregate case works |
| `struct { int elements[2]; }` | Rejected | One direct member can consume two aggregate initializers |
| `struct { int& reference; }` | Rejected with this `any` | Conversion fixture changes reference support |
| `struct OneBase : TwoBaseMembers {}` | Accepted by concept; alias hard-errors | One aggregate base element can decompose into multiple fields |
| Empty base plus one integer member | Rejected | Aggregate element count includes the empty base |
| Current private move-only owner | Rejected | Not an aggregate; external decomposition also violates member access |
| Public-field owner with deleted copy constructor | Rejected | User-declared constructors make it nonaggregate |

The accepted-base alias gives Clang's diagnostic:
`type 'OneBase' decomposes into 2 elements, but only 1 name was provided`.
Trying to decompose the private owner gives:
`cannot decompose private member 'pointer_' of 'PrivateOwner'`.

A semantic resource marker is useful, but it cannot supply private member access
or construct a live nontrivial owning `T`. Neither selecting union storage nor
discovering a member type supplies that construction operation. The common base
centralizes the required operation instead of inferring ownership from shape.

The relevant language rules are the aggregate definition/element list and
structured-binding access/element rules: https://eel.is/c++draft/dcl.init.aggr
and https://eel.is/c++draft/dcl.struct.bind. Those live pages include later draft
features; the experiment itself was compiled in C++23 mode.

## What supported C++26 features change

The selected Android compiler is:

```text
Android (16134705, based on r574158c) clang version 21.0.0
LLVM revision 9f872551d3c681d06fd303b36f16ed5c274735eb
```

The compiler actually accepts structured-binding packs (P1061) and pack indexing
(P2662) in `-std=c++2c` mode. This was checked with `-Wall -Wextra -Werror
-pedantic` on the host and on `aarch64-linux-android37` and
`x86_64-linux-android37`, using the NDK's libc++ headers for Android targets.
Its observed feature macros are:

```text
__cplusplus                  202400L
__cpp_structured_bindings     202411L
__cpp_pack_indexing           202311L
```

These features remove the aggregate-initializer guesswork:

```cpp
template<class T>
auto single_field_identity(T& object) noexcept {
    auto& [...fields] = object;
    if constexpr (sizeof...(fields) == 1) {
        return std::type_identity<decltype(fields...[0])>{};
    } else {
        static_assert(sizeof...(fields) == 1,
                      "A single decomposed field is required");
        return std::type_identity<void>{};
    }
}
```

The discarded branch prevents out-of-bounds pack indexing for zero or multiple
bindings. Returning a placeholder identity after the failed assertion also
avoids a secondary `void::type` diagnostic when used through an alias.

The compiled [pack example](examples/structured_binding_packs.cpp) verifies:

| Type | Actual binding count |
| --- | --- |
| One pointer member | 1 |
| One array member containing two elements | 1 |
| One reference member | 1 |
| One base containing two inherited members | 2 |
| Empty base plus one member | 1 |
| Public-field nonaggregate move-only owner | 1 |
| Empty class | 0 |

Private member access is still enforced. Explicit friendship to the helper
permits decomposition of a private owner; a marker by itself does not. Calling
an unconstrained deduced-return helper inside `requires` still instantiates its
body, so an inaccessible decomposition gives a hard error instead of a false
concept. The example includes deliberate negative cases demonstrating both.

### The Clang builtin can guard decomposition

Clang 21 also provides `__builtin_structured_binding_size(T)`. Unlike that
deduced-return helper, it supports substitution failure in the immediate
constraint context:

```cpp
template<class T>
concept OneBinding = requires {
    requires __builtin_structured_binding_size(T) == 1;
};
```

The [builtin example](examples/clang_binding_size.cpp) passes strict compilation
on the host and both Android targets in **C++23 and C++26 modes**. It safely
rejects a scalar, union, incomplete type, and inaccessible private-field class.
A declared friend can inspect the private class successfully.

This builtin reports the structured-binding protocol's size. If a complete
`std::tuple_size<T>` advertises one element, the builtin accepts that count even
when `tuple_element` and `get` are missing. An explicit tuple protocol can also
expose one logical element from an object that physically contains two fields.
Therefore a binding count is not a complete physical-layout or ownership test.
The pack example includes a conservative `OneDirectField` guard that excludes
complete tuple protocols before extracting a directly bound member type.

For the exact one-field case, that builtin guard also permits ordinary C++23
`auto& [field] = object` extraction. The builtin example compiles this path for
an array member and a public nonaggregate owner, and safely rejects private,
multiple-field and tuple-protocol types. Thus this particular Clang-only
single-field helper does not require a language upgrade. C++26 packs and pack
indexing are useful when handling arbitrary binding counts generically.

The builtin's behavior is documented in the
[Clang 21 language extensions](https://releases.llvm.org/21.1.0/tools/clang/docs/LanguageExtensions.html#builtin-structured-binding-size-c).

C++26 makes reliable decomposition substantially simpler for supported types.
It still does not supply the native owner's semantic borrowing promise, grant
private access, or construct a live nontrivial owner without a suitable
constructor. The token and shared-storage approaches address those separate
requirements. No reflection features or unimplemented standard features are
required by these examples.

## Reproducing the examples

Use the selected Clang 21 compiler as `clang++` below. These are standalone
experiments, intentionally excluded from Bazel targets and CI.

```sh
clang++ -std=c++23 -O2 -Wall -Wextra -Werror -Wignored-attributes -pedantic \
  -Iinclude docs/design/examples/shared_ref_storage.cpp -o /tmp/ref-storage
/tmp/ref-storage

clang++ -std=c++23 -Wall -Wextra -Werror -pedantic -fsyntax-only \
  docs/design/examples/aggregate_arity.cpp
clang++ -std=c++23 -Wall -Wextra -Werror -pedantic -fsyntax-only \
  docs/design/examples/clang_binding_size.cpp
clang++ -std=c++2c -Wall -Wextra -Werror -pedantic -fsyntax-only \
  docs/design/examples/structured_binding_packs.cpp
```

Add either Android target flag above to reproduce Android syntax checks. Compile
`shared_ref_storage.cpp` with `-S -O2` to inspect the named wrapper/direct ABI
comparison functions. The pack example's `PROBE_PRIVATE_ACCESS`,
`PROBE_PRIVATE_SFINAE`, and `PROBE_WRONG_ARITY` definitions deliberately enable
expected compiler failures. The aggregate example has analogous
`PROBE_BASE_BINDING` and `PROBE_PRIVATE_BINDING` negative cases.
