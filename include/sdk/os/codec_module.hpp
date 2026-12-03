#pragma once

#include <backend/contracts/os/codec_module.hpp>
#include <backend/contracts/os/codec_symbols.hpp>
#include <backend/contracts/os/module_loader.hpp>
#include <backend/selected.hpp>
#include <core/owned.hpp>
#include <sdk/os/codec_abi.h>

#ifndef NDEBUG
#include <sdk/os/detail/codec_validation.hpp>
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace sdk::os {

#ifndef NDEBUG
namespace detail {

template<backend::contracts::os::ModuleLoader::Component C>
[[nodiscard]] std::expected<void, std::variant<Artifact::Error, typename C::Error>>
check_codec_artifact(const Artifact& artifact) noexcept {
    const auto page_size = C::page_size();
    if (!page_size) return std::unexpected(std::variant<Artifact::Error, typename C::Error>{
        std::in_place_index<1>, page_size.error()});
    auto checked = validate_codec_artifact(artifact, *page_size);
    if (!checked) return std::unexpected(std::variant<Artifact::Error, typename C::Error>{
        std::in_place_index<0>, checked.error()});
    return {};
}

template<backend::contracts::os::ModuleLoader::Component C>
[[nodiscard]] std::expected<void, std::variant<Artifact::Error, typename C::Error>>
check_codec_descriptor(const Artifact& artifact, const typename C::File& file) noexcept {
    using Failure = std::variant<Artifact::Error, typename C::Error>;
    const auto invalid = [](std::string_view message) noexcept {
        return std::unexpected(Failure{std::in_place_index<0>, Artifact::Error{
            Artifact::Code::invalid_artifact(), "codec descriptor", message}});
    };
    const auto immutable = file.immutable();
    if (!immutable) return std::unexpected(Failure{std::in_place_index<1>, immutable.error()});
    if (!*immutable) return invalid("Loading requires the original immutable sealed descriptor");
    const auto size = file.size();
    if (!size) return std::unexpected(Failure{std::in_place_index<1>, size.error()});
    if (*size != artifact.image.size()) return invalid("Sealed file size differs from the compiled artifact");
    std::array<std::uint8_t, 16384> bytes{};
    std::size_t position = 0;
    while (position < artifact.image.size()) {
        const auto requested = std::min(bytes.size(), artifact.image.size() - position);
        const auto count = file.read(position, std::span(bytes).first(requested));
        if (!count) return std::unexpected(Failure{std::in_place_index<1>, count.error()});
        if (*count == 0 || *count > requested ||
            std::memcmp(bytes.data(), artifact.image.data() + position, *count) != 0)
            return invalid("Sealed file differs from the compiled artifact");
        position += *count;
    }
    return {};
}

} // namespace detail
#endif // !NDEBUG

// Artifact/descriptor comparisons are debug frontend policy. Native factories,
// ownership transfer, actual loader failures and symbol resolution remain live
// in every build. Release callers supply compiler-produced artifact metadata.
template<backend::contracts::os::ModuleLoader::Provider T = backend::DefaultBackend>
class [[clang::trivial_abi]] CodecFile final {
    using Native = typename T::ModuleLoader;
    using Artifact = backend::contracts::os::CodecModule::Artifact;
    using Failure = std::variant<Artifact::Error, typename Native::Error>;

public:
    constexpr CodecFile() noexcept = default;

    [[nodiscard]] static std::expected<core::owned<CodecFile>, Failure> seal(const Artifact& artifact) noexcept {
#ifndef NDEBUG
        if (auto checked = detail::check_codec_artifact<Native>(artifact); !checked)
            return std::unexpected(std::move(checked.error()));
#endif
        auto file = Native::File::create();
        if (!file) return std::unexpected(Failure{std::in_place_index<1>, std::move(file.error())});
        std::size_t position = 0;
        while (position < artifact.image.size()) {
            auto count = file->get().write(position, std::span(artifact.image).subspan(position));
            if (!count) return std::unexpected(Failure{std::in_place_index<1>, std::move(count.error())});
            position += *count;
        }
        auto sealed = file->get().seal();
        if (!sealed) return std::unexpected(Failure{std::in_place_index<1>, std::move(sealed.error())});
        return core::owned<CodecFile>::adopt(CodecFile{file->detach()});
    }

    // The raw descriptor is consumed only after all applicable checks succeed.
    [[nodiscard]] static std::expected<core::owned<CodecFile>, Failure> adopt(
            [[maybe_unused]] const Artifact& artifact, int descriptor) noexcept {
#ifndef NDEBUG
        if (auto checked = detail::check_codec_artifact<Native>(artifact); !checked)
            return std::unexpected(std::move(checked.error()));
        if (auto checked = detail::check_codec_descriptor<Native>(artifact, Native::File::borrow(descriptor)); !checked)
            return std::unexpected(std::move(checked.error()));
#endif
        auto file = Native::File::adopt(descriptor);
        if (!file) return std::unexpected(Failure{std::in_place_index<1>, std::move(file.error())});
        return core::owned<CodecFile>::adopt(CodecFile{file->detach()});
    }

    [[nodiscard]] static std::expected<core::owned<CodecFile>, Failure> duplicate(
            [[maybe_unused]] const Artifact& artifact, int descriptor) noexcept {
#ifndef NDEBUG
        if (auto checked = detail::check_codec_artifact<Native>(artifact); !checked)
            return std::unexpected(std::move(checked.error()));
#endif
        auto file = Native::File::duplicate(descriptor);
        if (!file) return std::unexpected(Failure{std::in_place_index<1>, std::move(file.error())});
#ifndef NDEBUG
        if (auto checked = detail::check_codec_descriptor<Native>(artifact, file->get()); !checked)
            return std::unexpected(std::move(checked.error()));
#endif
        return core::owned<CodecFile>::adopt(CodecFile{file->detach()});
    }

    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return file_.descriptor() >= 0; }
    [[nodiscard, clang::always_inline]] int descriptor() const noexcept { return file_.descriptor(); }
    [[nodiscard, clang::always_inline]] std::expected<void, typename Native::Error> inherit(bool enabled) const noexcept {
        return file_.inherit(enabled);
    }
    [[clang::always_inline]] void release() noexcept { file_.release(); }

private:
    explicit constexpr CodecFile(typename Native::File file) noexcept : file_(file) {}
    typename Native::File file_;
};

template<backend::contracts::os::ModuleLoader::Provider T = backend::DefaultBackend>
class [[clang::trivial_abi]] CodecModule final {
    using Native = typename T::ModuleLoader;
    using Artifact = backend::contracts::os::CodecModule::Artifact;
    using Failure = std::variant<Artifact::Error, typename Native::Error>;

public:
    constexpr CodecModule() noexcept = default;

    // Loading always retains the inherited descriptor. It never reconstructs
    // executable bytes or depends on a pointer saved by the bootstrap process.
    [[nodiscard]] static std::expected<core::owned<CodecModule>, Failure> load(
            const Artifact& artifact, int inherited_descriptor,
            [[maybe_unused]] std::string_view expected_schema_id) noexcept {
#ifndef NDEBUG
        if (expected_schema_id != artifact.schema_id)
            return std::unexpected(Failure{std::in_place_index<0>, Artifact::Error{
                Artifact::Code::invalid_abi(), "codec schema", "Artifact differs from the generated wrapper schema"}});
        if (auto checked = detail::check_codec_artifact<Native>(artifact); !checked)
            return std::unexpected(std::move(checked.error()));
        if (!Native::is_process_machine(artifact.elf_machine))
            return std::unexpected(Failure{std::in_place_index<0>, Artifact::Error{
                Artifact::Code::invalid_artifact(), "codec architecture", "Module differs from the current process"}});
#endif
        auto file = Native::File::duplicate(inherited_descriptor);
        if (!file) return std::unexpected(Failure{std::in_place_index<1>, std::move(file.error())});
#ifndef NDEBUG
        if (auto checked = detail::check_codec_descriptor<Native>(artifact, file->get()); !checked)
            return std::unexpected(std::move(checked.error()));
#endif
        auto library = Native::Library::open(std::move(*file), artifact.module_name);
        if (!library) return std::unexpected(Failure{std::in_place_index<1>, std::move(library.error())});
#ifndef NDEBUG
        const auto identity_address = library->get().symbol(backend::contracts::os::CodecModule::identity_symbol);
        if (!identity_address) return std::unexpected(Failure{std::in_place_index<1>, identity_address.error()});
        codec_identity identity{};
        static_assert(sizeof(identity) == backend::contracts::os::CodecModule::identity_size);
        std::memcpy(&identity, *identity_address, sizeof(identity));
        if (identity.abi_version != artifact.abi_version || identity.record_size != sizeof(identity) ||
            std::memcmp(identity.schema_id, artifact.schema_id.data(), sizeof(identity.schema_id)) != 0)
            return std::unexpected(Failure{std::in_place_index<0>, Artifact::Error{
                Artifact::Code::invalid_abi(), "codec identity", "Generated schema or ABI differs"}});
#endif
        // One state and owned name table per loaded module. Entry lookup and
        // calls allocate nothing; metadata and symbols outlive the input value.
        auto state = std::make_unique<State>();
        state->schema = artifact.schema_id;
        state->entries.reserve(artifact.operations.size());
        for (const auto& name : artifact.operations) {
            auto symbol = library->get().symbol(name);
            if (!symbol) return std::unexpected(Failure{std::in_place_index<1>, std::move(symbol.error())});
            state->entries.push_back(typename State::Entry{name, *symbol});
        }
        state->library = std::move(*library);
        return core::owned<CodecModule>::adopt(CodecModule{state.release()});
    }

    // Generated wrappers bind an exact symbol to its generated function type.
    // Addresses and schema views expire with the module owner.
    [[nodiscard, clang::always_inline]] void* entry(std::string_view exact_symbol) const noexcept {
        if (!state_) return nullptr;
        const auto found = std::ranges::find(state_->entries, exact_symbol, &State::Entry::name);
        return found == state_->entries.end() ? nullptr : found->address;
    }
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return state_ != nullptr; }
    [[nodiscard, clang::always_inline]] std::size_t size() const noexcept { return state_ ? state_->entries.size() : 0; }
    [[nodiscard, clang::always_inline]] std::string_view schema_id() const noexcept {
        return state_ ? state_->schema : std::string_view{};
    }
    void release() noexcept { delete std::exchange(state_, nullptr); }

private:
    struct State {
        struct Entry { std::string name; void* address; };
        core::owned<typename Native::Library> library;
        std::string schema;
        std::vector<Entry> entries;
    };
    explicit constexpr CodecModule(State* state) noexcept : state_(state) {}
    State* state_ = nullptr;
};

} // namespace sdk::os
