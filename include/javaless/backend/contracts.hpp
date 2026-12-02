#pragma once

#include <javaless/core/ref.hpp>
#include <javaless/core/semantic.hpp>

#include <concepts>
#include <string_view>

namespace javaless::backend {

enum class Kind { android17, jni, test };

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
template<class Backend>
concept WindowBackend = requires(ref<typename Backend::State> state,
                                 ref<const typename Backend::State> constant) {
    typename Backend::Domain;
    requires (!semantic::is_frontend_domain<typename Backend::Domain>);
    { Backend::extent(constant) } noexcept ->
        std::same_as<semantic::Extent<typename Backend::Domain>>;
    { Backend::redraw(state) } noexcept ->
        std::same_as<semantic::Status<typename Backend::Domain>>;
};

template<class Backend>
concept ContextBackend = WindowBackend<Backend> &&
    requires(ref<typename Backend::State> state,
             ref<const typename Backend::State> constant) {
        { Backend::finish(state) } noexcept ->
            std::same_as<semantic::Status<typename Backend::Domain>>;
        { Backend::package_name(constant) } noexcept -> std::same_as<std::string_view>;
        { Backend::capabilities(constant) } noexcept ->
            std::same_as<semantic::Capabilities<typename Backend::Domain>>;
    };

} // namespace javaless::backend
