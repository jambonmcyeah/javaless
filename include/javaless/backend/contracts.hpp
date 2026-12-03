#pragma once

#include <javaless/core/ref.hpp>
#include <javaless/core/semantic.hpp>

#include <concepts>
#include <string_view>
#include <type_traits>

namespace jl::backend {

template<class DomainTag>
struct ContextTypes {
    using Domain = DomainTag;
    using ErrorCode = semantic::ErrorCode<Domain>;
    using Error = semantic::Error<Domain>;
    template<class T>
    using Result = semantic::Result<Domain, T>;
    using Status = semantic::Status<Domain>;
    using Extent = semantic::Extent<Domain>;
    using Capability = semantic::Capability<Domain>;
    using Capabilities = semantic::Capabilities<Domain>;
};

// State may be incomplete. The exact backend-domain result types and noexcept
// operations are consumed by the frontend templates, without any vtable.
template<class T>
concept Window = requires {
    typename T::State;
    typename T::Domain;
    requires (!std::is_void_v<typename T::State>);
    requires (!semantic::is_frontend_domain<typename T::Domain>);
} && requires(ref<typename T::State> state, ref<const typename T::State> constant) {
    { T::extent(constant) } noexcept ->
        std::same_as<semantic::Extent<typename T::Domain>>;
    { T::redraw(state) } noexcept ->
        std::same_as<semantic::Status<typename T::Domain>>;
};

template<class T>
concept Context = Window<T> &&
    requires(ref<typename T::State> state, ref<const typename T::State> constant) {
        { T::finish(state) } noexcept ->
            std::same_as<semantic::Status<typename T::Domain>>;
        { T::package_name(constant) } noexcept -> std::same_as<std::string_view>;
        { T::capabilities(constant) } noexcept ->
            std::same_as<semantic::Capabilities<typename T::Domain>>;
    };

} // namespace jl::backend
