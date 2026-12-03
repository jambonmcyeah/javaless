#pragma once

#include <backend/contracts/value_types.hpp>
#include <core/owned.hpp>

#include <concepts>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace backend::contracts::view::InputChannel {

// Only these statuses are constructed by frontend validation. All other native
// status values remain owned by the selected component and pass through intact.
template<class T>
concept Status = ClosedCode<T> && requires {
    { T::invalid_state() } noexcept -> std::same_as<T>;
    { T::invalid_argument() } noexcept -> std::same_as<T>;
};

template<class T>
concept Types = requires {
    typename T::Status;
    typename T::Error;
    typename T::Event;
    requires Status<typename T::Status>;
    requires std::is_nothrow_move_constructible_v<typename T::Error>;
    requires std::is_nothrow_destructible_v<typename T::Error>;
    requires std::is_nothrow_move_constructible_v<typename T::Event>;
    requires std::is_nothrow_destructible_v<typename T::Event>;
} && requires(typename T::Status status, typename T::Error& error,
              int native_status, std::string detail) {
    { typename T::Error{status, native_status, std::move(detail)} } noexcept -> std::same_as<typename T::Error>;
    { error.code } -> std::same_as<typename T::Status&>;
    { error.native_status } -> std::same_as<int&>;
    { error.detail } -> std::same_as<std::string&>;
};

// One receive operation returns one owned event or an empty optional for
// would-block. A delivered event must be acknowledged before another receive;
// providers reject another receive while that delivery is outstanding.
// acknowledge stages at most one reply; a false flush result means it is still
// pending. Native code never invokes an application callback.
template<class T>
concept Component = core::Reference<T> && Types<T> && requires(const T& channel,
        const typename T::Event& event, int descriptor, std::string name, bool handled) {
    { T::adopt_socket(descriptor, std::move(name)) } noexcept ->
        std::same_as<std::expected<core::owned<T>, typename T::Error>>;
    { channel.valid() } noexcept -> std::same_as<bool>;
    { channel.descriptor() } noexcept -> std::same_as<int>;
    { channel.name() } noexcept -> std::same_as<std::string_view>;
    { channel.receive() } noexcept -> std::same_as<std::expected<std::optional<typename T::Event>, typename T::Error>>;
    { channel.acknowledge(event, handled) } noexcept -> std::same_as<std::expected<void, typename T::Error>>;
    { channel.flush_acknowledgement() } noexcept -> std::same_as<std::expected<bool, typename T::Error>>;
    { channel.pending_acknowledgement() } noexcept -> std::same_as<bool>;
};

template<class T>
concept Provider = requires {
    typename T::InputChannel;
    requires Component<typename T::InputChannel>;
};

// The declared callback result is exactly expected<bool, E>. Its public
// error_type member comes from that standard result specification, never an
// incidental field of a provider implementation.
template<class Function, class Event>
concept Callback = std::is_nothrow_invocable_v<Function&, const Event&> && requires {
    typename std::invoke_result_t<Function&, const Event&>::error_type;
    requires std::same_as<std::invoke_result_t<Function&, const Event&>,
        std::expected<bool, typename std::invoke_result_t<Function&, const Event&>::error_type>>;
    requires std::is_nothrow_move_constructible_v<
        typename std::invoke_result_t<Function&, const Event&>::error_type>;
    requires std::is_nothrow_destructible_v<
        typename std::invoke_result_t<Function&, const Event&>::error_type>;
};

} // namespace backend::contracts::view::InputChannel
