// Assembly-only checks using the same owning types as the lifetime tests.
#include "tests/ref_test.cpp"

using PointerFrontend = reference_test::Frontend<reference_test::NativeOwner>;
using IntegerFrontend = reference_test::Frontend<reference_test::IntegerOwner>;
using NestedFrontend = reference_test::Frontend<PointerFrontend>;
using SmallFrontend = reference_test::Frontend<reference_test::SmallData>;
using DataFrontend = reference_test::Frontend<reference_test::CompositeData>;

extern "C" {
[[clang::noinline]] int pointer_read(jl::ref<const PointerFrontend> value) noexcept { return value->value(); }
[[clang::noinline]] int raw_pointer_read(const int* value) noexcept { return *value; }
int pointer_borrow(const PointerFrontend& value) noexcept { return pointer_read(value); }
int raw_pointer_borrow(const int* const& value) noexcept { return raw_pointer_read(value); }
int pointer_copy(jl::ref<PointerFrontend> value) noexcept {
    jl::ref copied = value;
    jl::ref<const PointerFrontend> immutable = copied;
    return pointer_read(immutable);
}
int raw_pointer_copy(const int* value) noexcept { return raw_pointer_read(value); }

[[clang::noinline]] int integer_read(jl::ref<const IntegerFrontend> value) noexcept { return value->value(); }
[[clang::noinline]] int raw_integer_read(int value) noexcept { return value; }
int integer_borrow(const IntegerFrontend& value) noexcept { return integer_read(value); }
int raw_integer_borrow(const int& value) noexcept { return raw_integer_read(value); }
int integer_copy(jl::ref<IntegerFrontend> value) noexcept {
    jl::ref copied = value;
    jl::ref<const IntegerFrontend> immutable = copied;
    return integer_read(immutable);
}
int raw_integer_copy(int value) noexcept { return raw_integer_read(value); }

[[clang::noinline]] int nested_read(jl::ref<const NestedFrontend> value) noexcept { return value->value(); }
int nested_borrow(const NestedFrontend& value) noexcept { return nested_read(value); }
int nested_copy(jl::ref<NestedFrontend> value) noexcept {
    jl::ref copied = value;
    jl::ref<const NestedFrontend> immutable = copied;
    return nested_read(immutable);
}

[[clang::noinline]] int small_read(jl::ref<const SmallFrontend> value) noexcept { return value->value(); }
[[clang::noinline]] int direct_small_read(const SmallFrontend& value) noexcept { return value.value(); }
int small_borrow(const SmallFrontend& value) noexcept { return small_read(value); }
int direct_small_borrow(const SmallFrontend& value) noexcept { return direct_small_read(value); }
int small_copy(jl::ref<SmallFrontend> value) noexcept {
    jl::ref copied = value;
    jl::ref<const SmallFrontend> immutable = copied;
    return small_read(immutable);
}
int direct_small_copy(const SmallFrontend& value) noexcept { return direct_small_read(value); }

[[clang::noinline]] int data_read(jl::ref<const DataFrontend> value) noexcept { return value->value(); }
[[clang::noinline]] int direct_data_read(const DataFrontend& value) noexcept { return value.value(); }
int data_borrow(const DataFrontend& value) noexcept { return data_read(value); }
int direct_data_borrow(const DataFrontend& value) noexcept { return direct_data_read(value); }
int data_copy(jl::ref<DataFrontend> value) noexcept {
    jl::ref copied = value;
    jl::ref<const DataFrontend> immutable = copied;
    return data_read(immutable);
}
int direct_data_copy(const DataFrontend& value) noexcept { return direct_data_read(value); }

[[clang::noinline]] int* identity_read(jl::ref<const reference_test::NativeOwner> value) noexcept { return value->native_handle(); }
[[clang::noinline]] int* raw_identity_read(int* value) noexcept { return value; }
int* identity_copy(jl::ref<reference_test::NativeOwner> value) noexcept {
    jl::ref copied = value;
    jl::ref<const reference_test::NativeOwner> immutable = copied;
    return identity_read(immutable);
}
int* raw_identity_copy(int* value) noexcept { return raw_identity_read(value); }
}
