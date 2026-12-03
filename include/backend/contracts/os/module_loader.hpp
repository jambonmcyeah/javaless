#pragma once

#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace backend::contracts::os::ModuleLoader {

template<class T>
concept Status = ClosedCode<T> && requires {
    { T::invalid_descriptor() } noexcept -> std::same_as<T>;
    { T::system_failure() } noexcept -> std::same_as<T>;
    { T::loader_failure() } noexcept -> std::same_as<T>;
    { T::missing_symbol() } noexcept -> std::same_as<T>;
};

template<class T, class S>
concept Error = Status<S> && std::is_nothrow_copy_constructible_v<T> &&
    std::is_nothrow_move_constructible_v<T> && requires(const T& error) {
        { error.code } -> std::same_as<const S&>;
        { error.system_code } -> std::same_as<const int&>;
        { error.operation() } noexcept -> std::same_as<std::string_view>;
        { error.message() } noexcept -> std::same_as<std::string_view>;
    };

template<class T, class C>
concept File = core::Reference<T> && requires(const T& file, int descriptor,
        std::span<const std::uint8_t> bytes, std::span<std::uint8_t> output, std::size_t offset) {
    { T::borrow(descriptor) } noexcept -> std::same_as<T>;
    { T::adopt(descriptor) } noexcept -> std::same_as<std::expected<core::owned<T>, typename C::Error>>;
    { T::duplicate(descriptor) } noexcept -> std::same_as<std::expected<core::owned<T>, typename C::Error>>;
    { T::create() } noexcept -> std::same_as<std::expected<core::owned<T>, typename C::Error>>;
    { file.descriptor() } noexcept -> std::same_as<int>;
    { file.inherit(bool{}) } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
    { file.immutable() } noexcept -> std::same_as<std::expected<bool, typename C::Error>>;
    { file.size() } noexcept -> std::same_as<std::expected<std::size_t, typename C::Error>>;
    { file.read(offset, output) } noexcept -> std::same_as<std::expected<std::size_t, typename C::Error>>;
    { file.write(offset, bytes) } noexcept -> std::same_as<std::expected<std::size_t, typename C::Error>>;
    { file.seal() } noexcept -> std::same_as<std::expected<void, typename C::Error>>;
};

template<class T, class C>
concept Library = core::Reference<T> && requires(const T& library,
        core::owned<typename C::File> file, std::string_view name) {
    { T::open(std::move(file), name) } noexcept -> std::same_as<std::expected<core::owned<T>, typename C::Error>>;
    { library.symbol(name) } noexcept -> std::same_as<std::expected<void*, typename C::Error>>;
};

// Explicit associated types and native-shaped operations. The component does
// not know the artifact format, a codec schema, or an Android source version.
// A nonempty successful write advances by 1..bytes.size(); zero progress is a
// native error. Frontends orchestrate partial writes and the final seal call.
// File ownership transfers into Library::open even on failure. Symbols remain
// borrowed until the library owner releases its native handle.
template<class C>
concept Component = requires {
    typename C::Status;
    requires Status<typename C::Status>;
    typename C::Error;
    requires Error<typename C::Error, typename C::Status>;
    typename C::File;
    requires File<typename C::File, C>;
    typename C::Library;
    requires Library<typename C::Library, C>;
    { C::is_process_machine(std::uint16_t{}) } noexcept -> std::same_as<bool>;
    { C::page_size() } noexcept -> std::same_as<std::expected<std::size_t, typename C::Error>>;
};

template<class T>
concept Provider = requires {
    typename T::ModuleLoader;
    requires Component<typename T::ModuleLoader>;
};

} // namespace backend::contracts::os::ModuleLoader
