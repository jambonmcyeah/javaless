#pragma once

#include <backend/contracts/hardware/hardware_buffer.hpp>
#include <core/semantic.hpp>

#include <concepts>
#include <expected>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

namespace backend::contracts::view::SurfaceControl {

template<class T>
concept Status = ClosedCode<T> && requires {
    { T::invalid_argument() } noexcept -> std::same_as<T>;
    { T::invalid_state() } noexcept -> std::same_as<T>;
};

template<class T>
concept Visibility = ClosedCode<T> && requires {
    { T::visible() } noexcept -> std::same_as<T>;
    { T::hidden() } noexcept -> std::same_as<T>;
};

template<class T>
concept Transparency = ClosedCode<T> && requires {
    { T::opaque() } noexcept -> std::same_as<T>;
    { T::translucent() } noexcept -> std::same_as<T>;
};

template<class T>
concept Types = requires {
    typename T::Status;
    typename T::Error;
    typename T::Visibility;
    typename T::Transparency;
    requires Status<typename T::Status>;
    requires Visibility<typename T::Visibility>;
    requires Transparency<typename T::Transparency>;
    requires std::is_nothrow_move_constructible_v<typename T::Error>;
    requires std::is_nothrow_destructible_v<typename T::Error>;
} && requires(typename T::Status status, typename T::Error& error, int native_status, std::string detail) {
    { typename T::Error{status, native_status, std::move(detail)} } noexcept -> std::same_as<typename T::Error>;
    { error.code } -> std::same_as<typename T::Status&>;
    { error.native_status } -> std::same_as<int&>;
    { error.detail } -> std::same_as<std::string&>;
};

// H is the selected HardwareBuffer component, not a type inferred from fields.
// Presentation borrows its exact Buffer and consumes its exact owned Fence on
// every path. Success means submitted, not displayed. The target owner must
// remain alive; this operation never invokes application code.
template<class T, class H>
concept Component = core::Reference<T> && Types<T> && hardware::HardwareBuffer::Component<H> &&
    requires(const T& surface, typename H::Buffer buffer, core::owned<typename H::Fence> fence,
             core::semantic::Extent extent, std::int32_t z_order,
             typename T::Visibility visibility, typename T::Transparency transparency) {
        { surface.valid() } noexcept -> std::same_as<bool>;
        { surface.present(buffer, std::move(fence), extent, z_order, visibility, transparency) } noexcept ->
            std::same_as<std::expected<void, typename T::Error>>;
    };

template<class T>
concept Provider = hardware::HardwareBuffer::Provider<T> && requires {
    typename T::SurfaceControl;
    requires Component<typename T::SurfaceControl, typename T::HardwareBuffer>;
};

// The SDK supplies its portable frame value as Frame. Contracts do not import
// frontend types or obtain associated names from implementation fields.
template<class Function, class Frame>
concept Callback = std::is_nothrow_invocable_v<Function&, Frame> && requires {
    typename std::invoke_result_t<Function&, Frame>::error_type;
    requires std::same_as<std::invoke_result_t<Function&, Frame>,
        std::expected<void, typename std::invoke_result_t<Function&, Frame>::error_type>>;
    requires std::is_nothrow_move_constructible_v<typename std::invoke_result_t<Function&, Frame>::error_type>;
    requires std::is_nothrow_destructible_v<typename std::invoke_result_t<Function&, Frame>::error_type>;
};

} // namespace backend::contracts::view::SurfaceControl
