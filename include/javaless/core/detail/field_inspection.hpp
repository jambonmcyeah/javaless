#pragma once

#include <cstddef>
#include <type_traits>
#include <utility>

// This is the only compiler-specific field-inspection implementation. Ownership
// policy consumes the two operations below; callback formats and argument forms
// must not escape this header. A future standard-reflection implementation can
// replace it while preserving the same predicate/visitor contract and tests.
//
// Participating ownership chains must use ordinary unary-address semantics.
// A nested overloaded operator& may redirect the compiler's opaque-field address
// to an unrelated object. Detectable overloads are rejected as an extra guard,
// but that semantic requirement cannot be proved from the returned address type.
namespace jl::detail::inspection {

static_assert(__has_builtin(__builtin_dump_struct),
              "Field inspection currently requires Clang's __builtin_dump_struct");

namespace detail {

struct State {
    unsigned fields = 0;
    bool supported = true;
};

constexpr bool address_format(const char* format) noexcept {
    for (std::size_t i = 0; format[i]; ++i) {
        if (format[i] == '*' && format[i + 1] == '%' && format[i + 2] == 'p') {
            return true;
        }
    }
    return false;
}

template<class Visitor, bool Validate = true>
struct Callback {
    State& state;
    Visitor& visitor;

    template<class... Args>
        requires (sizeof...(Args) != 5)
    [[clang::always_inline]] constexpr void operator()(const char* format, Args&&... args) const noexcept {
        if constexpr (sizeof...(Args) >= 2) {
            using Indent = std::remove_reference_t<Args...[0]>;
            // The builtin emits a two-space literal for immediate members.
            if constexpr (std::is_array_v<Indent> && std::extent_v<Indent> == 3) {
                if constexpr (sizeof...(Args) == 2) {
                    state.supported = false; // A direct base-class event.
                } else if constexpr (sizeof...(Args) == 3) {
                    ++state.fields;
                    state.supported = false; // Recursively expanded aggregate member.
                } else if constexpr (sizeof...(Args) == 4) {
                    ++state.fields;
                    using FieldArg = Args...[3];
                    using Value = std::remove_reference_t<FieldArg>;
                    if constexpr (std::is_lvalue_reference_v<FieldArg>) {
                        static_assert(noexcept(visitor(args...[3])));
                        visitor(args...[3]);
                    } else if constexpr (std::is_pointer_v<Value> &&
                                         !std::is_void_v<std::remove_pointer_t<Value>>) {
                        if constexpr (Validate) {
                            if (address_format(format)) {
                                static_assert(noexcept(visitor(*args...[3])));
                                visitor(*args...[3]);
                            } else {
                                state.supported = false;
                            }
                        } else {
                            // visit_single_field's constraint already proved
                            // this form. Do not scan format strings at runtime.
                            static_assert(noexcept(visitor(*args...[3])));
                            visitor(*args...[3]);
                        }
                    } else {
                        state.supported = false;
                    }
                } else {
                    state.supported = false;
                }
            }
        }
    }

    // Bit-fields have an extra width argument. Accepting their value makes an
    // unknown bit-field fail the constant-expression probe instead of causing
    // a hard reference-binding diagnostic. Runtime visitation excludes them.
    template<class Indent, class Type, class Name, class Width, class Value>
    constexpr void operator()(const char*, Indent&&, Type&&, Name&&, Width&&, Value) const noexcept {
        state.supported = false;
    }
};

template<class T>
consteval bool custom_address() noexcept {
    using U = std::remove_cv_t<T>;
    return requires(U& value) { value.operator&(); }
        || requires(const U& value) { value.operator&(); }
        || requires(volatile U& value) { value.operator&(); }
        || requires(const volatile U& value) { value.operator&(); }
        || requires(U& value) { operator&(value); }
        || requires(const U& value) { operator&(value); }
        || requires(volatile U& value) { operator&(value); }
        || requires(const volatile U& value) { operator&(value); };
}

template<class Predicate>
struct TypeVisitor {
    bool accepted = true;

    template<class Member>
    constexpr void operator()(Member&) noexcept {
        if constexpr (std::is_class_v<Member> && custom_address<Member>()) {
            accepted = false;
        } else {
            accepted = accepted && Predicate{}(std::type_identity<Member>{});
        }
    }
};

template<class T, class Predicate>
constexpr bool evaluate(T& owner) noexcept {
    State state;
    TypeVisitor<Predicate> visitor;
    __builtin_dump_struct(__builtin_addressof(owner), Callback<TypeVisitor<Predicate>>{state, visitor});
    return state.supported && state.fields == 1 && visitor.accepted;
}

template<class T, class Predicate>
auto probe(T& owner) noexcept {
    // P2280 permits type-only inspection through this unknown reference. No
    // T object is constructed, no field value is read, and no extern probe is
    // required. A value-reading callback cannot satisfy this constant expression.
    if constexpr (requires { typename std::bool_constant<evaluate<T, Predicate>(owner)>; }) {
        return std::bool_constant<evaluate<T, Predicate>(owner)>{};
    } else {
        return std::false_type{};
    }
}

struct Any {
    template<class T>
    constexpr bool operator()(std::type_identity<T>) const noexcept { return true; }
};

} // namespace detail

// Predicate{}(type_identity<Member>{}) must be constexpr and noexcept. Member
// retains its cv-qualification. Unsupported, inaccessible or nonaddressable
// shapes return false; only one direct, nonaggregate member is supported here.
template<class T, class Predicate>
consteval bool single_field_satisfies() noexcept {
    if constexpr (requires { sizeof(T); } && std::is_class_v<T> && !std::is_union_v<T>) {
        // Keep expansion in an immediate constraint context so private, deleted
        // and ambiguous field-address operators produce a false result.
        if constexpr (requires(T& owner, detail::Callback<detail::TypeVisitor<Predicate>> callback) {
            __builtin_dump_struct(__builtin_addressof(owner), callback);
        }) {
            return decltype(detail::probe<T, Predicate>(std::declval<T&>()))::value;
        } else {
            return false;
        }
    } else {
        return false;
    }
}

// Invoke the noexcept visitor with the actual member lvalue, preserving const.
// Compile-time validation allows runtime forwarding to omit metadata parsing.
template<class T, class Visitor>
    requires (single_field_satisfies<T, detail::Any>())
[[clang::always_inline]] constexpr void visit_single_field(T& owner, Visitor&& visitor) noexcept {
    detail::State state;
    __builtin_dump_struct(__builtin_addressof(owner),
                          detail::Callback<std::remove_reference_t<Visitor>, false>{state, visitor});
}

} // namespace jl::detail::inspection
