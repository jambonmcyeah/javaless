# Borrowed references

`jl::ref<T>` expresses a non-owning argument without changing the owner's
lifetime. Its representation follows the type it borrows:

| Borrowed type | Representation | Access |
| --- | --- | --- |
| An eligible native identity owner | A real owner facade inside a union | `const T&` |
| A transparent frontend containing an eligible owner | The same facade, inferred recursively | `const T&` |
| An ordinary data-owning object | A reference to the original object | `T&`, with the original const qualification |

The resource facade copies only the pointer or integer identity. Its destructor
does not run the owner's cleanup. The actual owner keeps the resource alive.
Ordinary references preserve the original object's address and state.

## Declaring owners

Only the native identity leaf adds a marker:

```cpp
using is_resource_type = std::true_type;
```

`jl::ResourceType<T>` recognizes that marker. `jl::ResourceReferenceOwner<T>`
checks the supported representation and recursively follows a single owning
member. A frontend needs no marker, borrowing constructor, friend declaration,
storage base, or external member registration.

For example, these declaration excerpts show the relevant parts of a native
owner and a generic frontend. Their normal move-only ownership operations and
resource factories are omitted:

```cpp
struct NativeIdentity;

class [[clang::trivial_abi]] NativeBuffer final {
public:
    using is_resource_type = std::true_type;
    NativeBuffer() noexcept = default;
    // Normal move-only RAII operations and resource API.
private:
    NativeIdentity* native_ = nullptr;
};

template<class Provider>
class [[clang::trivial_abi]] HardwareBuffer final {
public:
    HardwareBuffer() noexcept = default;
    // Normal move-only frontend operations.
private:
    typename Provider::HardwareBuffer backend_;
};
```

If `Provider::HardwareBuffer` is an eligible resource owner, the frontend uses
resource borrowing automatically. If that component owns ordinary data, the
same frontend declaration uses reference storage. A small unmarked object with
a scalar field does not become a resource merely because it fits in one word.
An explicitly marked leaf that fails the resource requirements is rejected.

## Resource contract

Every owner in an inferred resource chain must satisfy the following contract.

- It is a standard-layout, move-only class occupying at most one pointer-sized
  word, with effective Clang value-ABI support and nonthrowing move construction
  and destruction. Annotate the owner and frontend with `[[clang::trivial_abi]]`.
- Default construction produces an empty owner without acquiring or retaining
  a resource, allocating, or performing other side effects. This applies to
  inferred frontends as well as marked leaves. Keep that constructor visible
  in the header so the optimizer can eliminate empty facade setup.
- A marked leaf has one assignable, nonvolatile pointer or integer member.
  An inferred wrapper has one eligible owning member. The current inspection
  implementation conservatively rejects unsupported structures.
- Address-taking has ordinary semantics throughout the chain. In particular,
  an overloaded unary `operator&` must not redirect to another object or add
  side effects. The helper rejects detectable overloads, but an overload that
  changes the returned type can conceal the original member type from Clang's
  debugging builtin. Such types are outside this contract.
- Ownership-changing operations require a mutable owner. Const operations may
  operate on the underlying resource, as Android's Parcel and buffer APIs do,
  without moving ownership out of the facade.

Layout and `noexcept` checks cannot prove the semantic requirements. The marker
and transparent-wrapper convention are an implementation promise. The facade
is genuinely default-constructed; its identity is then assigned through real
member references. No owner is copied, moved, or reconstructed from raw bytes.

## Using a borrow

```cpp
bool usable(jl::ref<const Buffer> buffer) noexcept {
    return buffer->valid();
}

void update(jl::ref<int> count) noexcept {
    count = 4;
}
```

An lvalue owner can initialize the parameter implicitly. `jl::ref borrowed{owner}`
also deduces the owner type. Copies preserve the borrow; ordinary assignment
writes through to the original object. Resource-borrow assignment is disabled.

Use `->`, `*`, or `get()` to access the object. Call, subscript, equality and
three-way comparison operations forward when the owner supports them. Ordinary
borrows also convert to `T&`. C++ cannot overload dot syntax or make template
argument deduction treat a wrapper as a language reference.

Temporary owners cannot initialize a borrow. Resource access returns a const
facade, so moving an owner out or calling its nonconst `release()` is unavailable.
Implicit conversion to a facade reference is permitted only from an lvalue
`ref`. Any pointer or reference explicitly obtained from a resource facade
lasts only as long as that `ref` object. The original owner must keep the native
resource alive for every operation through any borrow.

## Replaceable field inspection

All compiler-specific inspection lives in
`include/javaless/core/detail/field_inspection.hpp`. Ownership policy consumes
only these two operations in `jl::detail::inspection`:

```cpp
template<class T, class Predicate>
consteval bool single_field_satisfies() noexcept;

template<class T, class Visitor>
constexpr void visit_single_field(T& owner, Visitor&& visitor) noexcept;
```

The predicate receives `std::type_identity<Member>` without constructing an
owner or reading its stored values. The visitor receives the actual member
lvalue, preserving const and volatile qualifications. It is available only for
a supported single-field shape. The current adapter supports scalar and array
fields and nonaggregate class members; bases, bit-fields, unions and recursively
expanded aggregate members are rejected.

The implementation combines Clang's `__builtin_dump_struct` with type-only
constant evaluation through an unknown reference. Callback arity, indentation,
format recognition and pointer normalization are confined to this header.
Runtime visitation uses the already validated shape and performs no debug
format scanning or output. No external library or global probe object is added.

A standard-reflection implementation can replace this adapter while retaining
the predicate and visitor contracts. It must preserve member identity and cv
qualification, keep inspection free of object construction and value reads,
and preserve conservative rejection for unsupported shapes. Resource policy,
owner declarations and frontend APIs should not depend on the reflection
facility chosen to implement those operations.

`tests/field_inspection_test.cpp` exercises this boundary independently.
`tests/ref_test.cpp` covers borrowing, ownership and reference semantics.

## Performance evidence and limits

The direct hardware integration comparisons match their raw pointer, integer
or ordinary-reference counterparts in all 34 tested ARM64/x86_64 cases. The
separate core matrix matches 31 of 34 exact instruction comparisons. Its three
differences are synthetic ARM64 identity/copy cases: aggregate argument handling
adds an integer normalization instruction in one case, and interprocedural
returned-argument optimization removes raw scalar calls in two cases while the
corresponding facade calls remain. These results do not imply allocation,
retain/release, or a pointer-to-owner representation.

`[[clang::trivial_abi]]` makes a compact value ABI possible; it does not promise
identical scalar and aggregate ABI optimization at every non-inlined function
boundary. Keep small frontend forwarding operations visible and inline, and
measure the actual operations that cross those boundaries. Host and generated
code checks do not establish Android device behavior.

## Implementation references

- [Clang's documented dump-struct builtin](https://releases.llvm.org/21.1.0/tools/clang/docs/LanguageExtensions.html#builtin-dump-struct)
- [P2280: unknown references in constant expressions](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2022/p2280r4.html)
