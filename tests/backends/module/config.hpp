#pragma once

#include <backend/contracts/os/module_loader.hpp>
#include <sdk/os/codec_abi.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace testing::module {

struct Slot final {
    bool live = false;
    bool sealed = false;
    std::vector<std::uint8_t> bytes;
};

struct State final {
    std::array<Slot, 32> files;
    std::vector<std::string_view> operations;
    int files_closed = 0;
    int libraries_closed = 0;
    int duplicate_closes = 0;
    int validation_reads = 0;
    int page_queries = 0;
    int identity_queries = 0;
    bool fail_create = false;
    bool fail_write = false;
    bool fail_seal = false;
    bool fail_open = false;
    bool fail_symbol = false;
};

inline State state;

inline codec_identity identity = []() noexcept {
    codec_identity value{};
    value.abi_version = CODEC_ABI_VERSION;
    value.record_size = sizeof(value);
    std::ranges::fill(value.schema_id, 'a');
    return value;
}();

inline codec_status entry(codec_call*, std::int32_t* value) noexcept {
    *value = 73;
    return CODEC_OK;
}

// A memory-backed provider with slot identities and independent status values.
// No native loader, OS file operation, or platform header enters this fixture.
struct Loader final {
    class Status final {
    public:
        static constexpr Status invalid_descriptor() noexcept { return Status(107); }
        static constexpr Status system_failure() noexcept { return Status(211); }
        static constexpr Status loader_failure() noexcept { return Status(313); }
        static constexpr Status missing_symbol() noexcept { return Status(419); }
        friend constexpr bool operator==(Status, Status) noexcept = default;
    private:
        explicit constexpr Status(std::uint16_t value) noexcept : value_(value) {}
        std::uint16_t value_;
    };

    struct Error final {
        Status code;
        int system_code;
        std::string_view operation() const noexcept { return "independent module provider"; }
        std::string_view message() const noexcept { return "selected failure"; }
    };

    class File final {
    public:
        constexpr File() noexcept = default;
        static File borrow(int descriptor) noexcept {
            const auto index = descriptor - 100;
            if (index <= 0 || index >= static_cast<int>(state.files.size()) || !state.files[index].live) return {};
            return File(static_cast<unsigned>(index));
        }
        static std::expected<core::owned<File>, Error> adopt(int descriptor) noexcept {
            state.operations.push_back("adopt");
            const auto file = borrow(descriptor);
            if (!file.index_) return std::unexpected(Error{Status::invalid_descriptor(), 11});
            return core::owned<File>::adopt(file);
        }
        static std::expected<core::owned<File>, Error> create() noexcept {
            state.operations.push_back("create");
            if (state.fail_create) return std::unexpected(Error{Status::system_failure(), 17});
            for (unsigned index = 1; index < state.files.size(); ++index) {
                if (!state.files[index].live) {
                    state.files[index] = Slot{true, false, {}};
                    return core::owned<File>::adopt(File(index));
                }
            }
            return std::unexpected(Error{Status::system_failure(), 19});
        }
        static std::expected<core::owned<File>, Error> duplicate(int descriptor) noexcept {
            state.operations.push_back("duplicate");
            const auto source = borrow(descriptor);
            if (!source.index_) return std::unexpected(Error{Status::invalid_descriptor(), 23});
            auto owner = create();
            if (!owner) return owner;
            state.files[owner->get().index_] = state.files[source.index_];
            return owner;
        }
        int descriptor() const noexcept { return index_ ? 100 + static_cast<int>(index_) : -1; }
        std::expected<void, Error> inherit(bool) const noexcept {
            state.operations.push_back("inherit");
            if (!index_) return std::unexpected(Error{Status::invalid_descriptor(), 29});
            return {};
        }
        std::expected<bool, Error> immutable() const noexcept {
            ++state.validation_reads;
            if (!index_) return std::unexpected(Error{Status::invalid_descriptor(), 31});
            return state.files[index_].sealed;
        }
        std::expected<std::size_t, Error> size() const noexcept {
            ++state.validation_reads;
            if (!index_) return std::unexpected(Error{Status::invalid_descriptor(), 37});
            return state.files[index_].bytes.size();
        }
        std::expected<std::size_t, Error> read(std::size_t offset, std::span<std::uint8_t> output) const noexcept {
            ++state.validation_reads;
            if (!index_) return std::unexpected(Error{Status::invalid_descriptor(), 41});
            const auto& bytes = state.files[index_].bytes;
            if (offset >= bytes.size()) return 0;
            const auto count = std::min(output.size(), bytes.size() - offset);
            std::copy_n(bytes.begin() + offset, count, output.begin());
            return count;
        }
        std::expected<std::size_t, Error> write(std::size_t offset, std::span<const std::uint8_t> input) const noexcept {
            state.operations.push_back("write");
            if (!index_ || state.fail_write) return std::unexpected(Error{Status::system_failure(), 43});
            auto& bytes = state.files[index_].bytes;
            if (offset != bytes.size()) return std::unexpected(Error{Status::system_failure(), 47});
            // Force the frontend to orchestrate partial writes.
            const auto count = std::min(input.size(), std::size_t{1021});
            bytes.insert(bytes.end(), input.begin(), input.begin() + count);
            return count;
        }
        std::expected<void, Error> seal() const noexcept {
            state.operations.push_back("seal");
            if (!index_ || state.fail_seal) return std::unexpected(Error{Status::system_failure(), 53});
            state.files[index_].sealed = true;
            return {};
        }
        void release() noexcept {
            if (const auto index = std::exchange(index_, 0U)) {
                if (!state.files[index].live) ++state.duplicate_closes;
                else { state.files[index].live = false; ++state.files_closed; }
            }
        }
    private:
        explicit constexpr File(unsigned index) noexcept : index_(index) {}
        unsigned index_ = 0;
    };

    class Library final {
    public:
        constexpr Library() noexcept = default;
        static std::expected<core::owned<Library>, Error> open(core::owned<File> file, std::string_view) noexcept {
            state.operations.push_back("open");
            if (state.fail_open) return std::unexpected(Error{Status::loader_failure(), 59});
            return core::owned<Library>::adopt(Library(file.detach()));
        }
        std::expected<void*, Error> symbol(std::string_view name) const noexcept {
            state.operations.push_back("symbol");
            if (state.fail_symbol) return std::unexpected(Error{Status::missing_symbol(), 61});
            if (name == "codec_v1_identity") { ++state.identity_queries; return &identity; }
            if (name == "codec_v1_fixture_first" || name == "codec_v1_fixture_second")
                return reinterpret_cast<void*>(&entry);
            return std::unexpected(Error{Status::missing_symbol(), 67});
        }
        void release() noexcept {
            if (file_.descriptor() >= 0) { ++state.libraries_closed; file_.release(); }
        }
    private:
        explicit constexpr Library(File file) noexcept : file_(file) {}
        File file_;
    };

    static bool is_process_machine(std::uint16_t machine) noexcept { return machine == 62; }
    static std::expected<std::size_t, Error> page_size() noexcept { ++state.page_queries; return 4096; }
};

struct Provider final { using ModuleLoader = Loader; };

static_assert(backend::contracts::os::ModuleLoader::Provider<Provider>);

} // namespace testing::module

namespace backend { using DefaultBackend = testing::module::Provider; }
