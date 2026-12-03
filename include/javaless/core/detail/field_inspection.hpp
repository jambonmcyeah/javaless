#pragma once

// The only compiler-specific field-inspection implementation. Ref policy sees
// just single_field_satisfies<T, Predicate>() and visit_single_field(object, f).
// Replace these two operations when standard reflection is available; none of
// the dump callback format or argument conventions belong in ownership policy.
//
// This adapter supports exactly one addressable, direct, nonaggregate member.
// It rejects unsupported shapes conservatively. Participating ownership chains
// must use ordinary unary-address semantics: a nested overloaded operator& can
// make the compiler's opaque-field address refer to an unrelated object. Visible
// overloads on the reported member type are rejected as an additional guard.
#include <cstddef>
#include <type_traits>
#include <utility>

namespace jl::detail::inspection {
namespace detail {
struct State {
    unsigned fields = 0;
    bool supported = true;
};
constexpr bool address_format(const char* format) noexcept {
    for (std::size_t i=0;format[i];++i)
        if(format[i]=='*' && format[i+1]=='%' && format[i+2]=='p') return true;
    return false;
}
template<class Visitor,bool Validate=true>
struct Callback {
    State& state;
    Visitor& visitor;
    template<class... A> requires(sizeof...(A)!=5)
    [[clang::always_inline]] constexpr void operator()(const char* format,A&&... args) const noexcept {
        if constexpr(sizeof...(A)>=2) {
            using Indent=std::remove_reference_t<A...[0]>;
            if constexpr(std::is_array_v<Indent> && std::extent_v<Indent> == 3) {
                if constexpr(sizeof...(A)==2) {
                    state.supported=false; // A direct base-class event.
                } else if constexpr(sizeof...(A)==3) {
                    ++state.fields;
                    state.supported=false; // An aggregate member is recursively expanded.
                } else if constexpr(sizeof...(A)==4) {
                    ++state.fields;
                    using FieldArg=A...[3];
                    using Value=std::remove_reference_t<FieldArg>;
                    if constexpr(std::is_lvalue_reference_v<FieldArg>) {
                        static_assert(noexcept(visitor(args...[3])));
                        visitor(args...[3]);
                    } else if constexpr(std::is_pointer_v<Value> && !std::is_void_v<std::remove_pointer_t<Value>>) {
                        if constexpr(Validate) {
                            if(address_format(format)) {
                                static_assert(noexcept(visitor(*args...[3])));
                                visitor(*args...[3]);
                            } else state.supported=false;
                        } else {
                            static_assert(noexcept(visitor(*args...[3])));
                            visitor(*args...[3]);
                        }
                    } else state.supported=false;
                } else state.supported=false;
            }
        }
    }
    // A bit-field has an extra width argument. Taking its value makes an unknown
    // bit-field fail the constant-expression probe below, rather than producing
    // a hard reference-binding diagnostic. This overload is never used by the
    // constrained runtime visitor.
    template<class I,class Type,class Name,class Width,class Value>
    constexpr void operator()(const char*,I&&,Type&&,Name&&,Width&&,Value) const noexcept {
        state.supported=false;
    }
};
template<class T>
consteval bool custom_address() noexcept {
    using U=std::remove_cv_t<T>;
    return requires(U& x) { x.operator&(); }
        || requires(const U& x) { x.operator&(); }
        || requires(volatile U& x) { x.operator&(); }
        || requires(const volatile U& x) { x.operator&(); }
        || requires(U& x) { operator&(x); }
        || requires(const U& x) { operator&(x); }
        || requires(volatile U& x) { operator&(x); }
        || requires(const volatile U& x) { operator&(x); };
}
template<class Predicate>
struct TypeVisitor {
    bool accepted=true;
    template<class Member>
    constexpr void operator()(Member&) noexcept {
        if constexpr(std::is_class_v<Member> && custom_address<Member>()) {
            accepted=false;
        } else accepted=accepted && Predicate{}(std::type_identity<Member>{});
    }
};
template<class T,class Predicate>
constexpr bool evaluate(T& owner) noexcept {
    State state;
    TypeVisitor<Predicate> visitor;
    __builtin_dump_struct(__builtin_addressof(owner),Callback<TypeVisitor<Predicate>>{state,visitor});
    return state.supported && state.fields==1 && visitor.accepted;
}
template<class T,class Predicate>
auto probe(T& owner) noexcept {
    if constexpr(requires { typename std::bool_constant<evaluate<T,Predicate>(owner)>; }) {
        return std::bool_constant<evaluate<T,Predicate>(owner)>{};
    } else return std::false_type{};
}
struct Any {
    template<class T> constexpr bool operator()(std::type_identity<T>) const noexcept { return true; }
};
} // namespace detail

template<class T,class Predicate>
consteval bool single_field_satisfies() noexcept {
    if constexpr(requires { sizeof(T); } && std::is_class_v<T> && !std::is_union_v<T>) {
        // Expansion errors such as inaccessible/deleted/ambiguous field
        // operator& must be checked here, in an immediate constraint context.
        if constexpr(requires(T& owner,detail::Callback<detail::TypeVisitor<Predicate>> callback) {
            __builtin_dump_struct(__builtin_addressof(owner),callback);
        }) {
            return decltype(detail::probe<T,Predicate>(std::declval<T&>()))::value;
        } else return false;
    } else return false;
}

template<class T,class Visitor>
    requires(single_field_satisfies<T,detail::Any>())
[[clang::always_inline]] constexpr void visit_single_field(T& owner,Visitor&& visitor) noexcept {
    detail::State state;
    __builtin_dump_struct(__builtin_addressof(owner),detail::Callback<std::remove_reference_t<Visitor>,false>{state,visitor});
}
} // namespace jl::detail::inspection
