#pragma once

#include <backend/contracts/os/module_loader.hpp>
#include <core/owned.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace backend::ndk::os {

// Stable Android dynamic loading and Linux descriptor operations. It contains
// no private framework symbols, schema rules or Android-version switches.
class ModuleLoader final {
public:
    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard]] static constexpr Status invalid_descriptor() noexcept { return Status(Value::invalid_descriptor); }
        [[nodiscard]] static constexpr Status system_failure() noexcept { return Status(Value::system_failure); }
        [[nodiscard]] static constexpr Status loader_failure() noexcept { return Status(Value::loader_failure); }
        [[nodiscard]] static constexpr Status missing_symbol() noexcept { return Status(Value::missing_symbol); }
        [[clang::always_inline]] friend constexpr bool operator==(Status, Status) noexcept = default;
    private:
        enum class Value { invalid_descriptor, system_failure, loader_failure, missing_symbol };
        explicit constexpr Status(Value value) noexcept : value_(value) {}
        Value value_;
    };

    class Error final {
    public:
        Error(Status status, std::string_view operation, std::string_view message, int native = 0) noexcept;
        [[nodiscard, clang::always_inline]] std::string_view operation() const noexcept { return {operation_.data(), operation_size_}; }
        [[nodiscard, clang::always_inline]] std::string_view message() const noexcept { return {message_.data(), message_size_}; }
        Status code;
        int system_code;
    private:
        std::array<char, 128> operation_{};
        std::array<char, 512> message_{};
        std::size_t operation_size_ = 0;
        std::size_t message_size_ = 0;
    };

    class [[clang::trivial_abi]] File final {
    public:
        constexpr File() noexcept = default;
        [[nodiscard, clang::always_inline]] static constexpr File borrow(int descriptor) noexcept { return File(descriptor); }
        // adopt consumes only on success; duplicate preserves the caller's FD.
        [[nodiscard]] static std::expected<core::owned<File>, Error> adopt(int descriptor) noexcept;
        [[nodiscard]] static std::expected<core::owned<File>, Error> duplicate(int descriptor) noexcept;
        [[nodiscard]] static std::expected<core::owned<File>, Error> create() noexcept;
        [[nodiscard, clang::always_inline]] constexpr int descriptor() const noexcept { return descriptor_; }
        [[nodiscard]] std::expected<void, Error> inherit(bool enabled) const noexcept;
        [[nodiscard]] std::expected<bool, Error> immutable() const noexcept;
        [[nodiscard]] std::expected<std::size_t, Error> size() const noexcept;
        [[nodiscard]] std::expected<std::size_t, Error> read(std::size_t offset, std::span<std::uint8_t> output) const noexcept;
        [[nodiscard]] std::expected<std::size_t, Error> write(std::size_t offset, std::span<const std::uint8_t> bytes) const noexcept;
        [[nodiscard]] std::expected<void, Error> seal() const noexcept;
        void release() noexcept;
    private:
        explicit constexpr File(int descriptor) noexcept : descriptor_(descriptor) {}
        int descriptor_ = -1;
    };

    class [[clang::trivial_abi]] Library final {
    public:
        constexpr Library() noexcept = default;
        [[nodiscard]] static std::expected<core::owned<Library>, Error> open(
            core::owned<File> file, std::string_view name) noexcept;
        [[nodiscard]] std::expected<void*, Error> symbol(std::string_view name) const noexcept;
        void release() noexcept;
    private:
        Library(void* library, File file) noexcept : library_(library), file_(file) {}
        void* library_ = nullptr;
        File file_;
    };

    // The argument is an encoded ELF file field, not an SDK category value.
    [[nodiscard]] static bool is_process_machine(std::uint16_t machine) noexcept;
    [[nodiscard]] static std::expected<std::size_t, Error> page_size() noexcept;
};

static_assert(backend::contracts::os::ModuleLoader::Component<ModuleLoader>);

} // namespace backend::ndk::os
