#pragma once

#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <expected>
#include <optional>
#include <variant>

namespace backend::contracts::os::Looper {

template<class T>
concept PrepareMode = ClosedCode<T> && requires {
    { T::callbacks_only() } noexcept -> std::same_as<T>;
    { T::allow_non_callbacks() } noexcept -> std::same_as<T>;
};

template<class T>
concept Events = ClosedCode<T> && requires(T value) {
    { T::none() } noexcept -> std::same_as<T>;
    { T::input() } noexcept -> std::same_as<T>;
    { T::output() } noexcept -> std::same_as<T>;
    { T::error() } noexcept -> std::same_as<T>;
    { T::hangup() } noexcept -> std::same_as<T>;
    { T::invalid() } noexcept -> std::same_as<T>;
    { value | value } noexcept -> std::same_as<T>;
    { value.contains(value) } noexcept -> std::same_as<bool>;
    { value.native_bits() } noexcept -> std::same_as<int>;
};

template<class T>
concept Status = ClosedCode<T> && requires {
    { T::invalid_state() } noexcept -> std::same_as<T>;
    { T::wrong_thread() } noexcept -> std::same_as<T>;
    { T::invalid_argument() } noexcept -> std::same_as<T>;
    { T::native_failure() } noexcept -> std::same_as<T>;
};

template<class T>
concept Codes = requires {
    typename T::PrepareMode;
    requires PrepareMode<typename T::PrepareMode>;
    typename T::Events;
    requires Events<typename T::Events>;
    typename T::Status;
    requires Status<typename T::Status>;
    typename T::Error;
    typename T::Wake;
    typename T::Timeout;
    typename T::Callbacks;
    typename T::DescriptorEvent;
    typename T::PollResult;
    requires std::same_as<typename T::PollResult,
        std::variant<typename T::Wake, typename T::Timeout,
                     typename T::Callbacks, typename T::DescriptorEvent>>;
} && requires(typename T::Error& error, typename T::DescriptorEvent& event,
              typename T::Status status, std::optional<int> native_result) {
    { typename T::Error{status, native_result} } noexcept -> std::same_as<typename T::Error>;
    { error.code } -> std::same_as<typename T::Status&>;
    { error.native_result } -> std::same_as<std::optional<int>&>;
    { event.descriptor } -> std::same_as<int&>;
    { event.identifier } -> std::same_as<int&>;
    { event.events } -> std::same_as<typename T::Events&>;
    { event.data } -> std::same_as<void*&>;
};

template<class T>
concept Component = core::Reference<T> && Codes<T> && requires(const T& looper,
        typename T::PrepareMode mode, typename T::Events events, int descriptor,
        int identifier, int timeout_milliseconds, void* data) {
    { T::prepare(mode) } noexcept -> std::same_as<std::expected<core::owned<T>, typename T::Error>>;
    { T::current() } noexcept -> std::same_as<T>;
    { looper.retain() } noexcept -> std::same_as<std::expected<core::owned<T>, typename T::Error>>;
    { looper.valid() } noexcept -> std::same_as<bool>;
    { looper.is_current_thread() } noexcept -> std::same_as<bool>;
    { looper.add_fd(descriptor, identifier, events, data) } noexcept ->
        std::same_as<std::expected<void, typename T::Error>>;
    { looper.remove_fd(descriptor) } noexcept -> std::same_as<std::expected<bool, typename T::Error>>;
    { looper.poll_once(timeout_milliseconds) } noexcept ->
        std::same_as<std::expected<typename T::PollResult, typename T::Error>>;
    { looper.wake() } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
};

template<class T>
concept Provider = requires {
    typename T::Looper;
    requires Component<typename T::Looper>;
};

} // namespace backend::contracts::os::Looper
