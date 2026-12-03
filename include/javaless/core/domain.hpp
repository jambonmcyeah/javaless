#pragma once

namespace jl::semantic {

// A provider's public values are always distinct from implementation values.
template<class Provider>
struct FrontendDomain {};

template<class Domain>
inline constexpr bool is_frontend_domain = false;

template<class Provider>
inline constexpr bool is_frontend_domain<FrontendDomain<Provider>> = true;

} // namespace jl::semantic
