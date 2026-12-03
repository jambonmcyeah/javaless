#pragma once

#include <backend/contracts/os/looper.hpp>

#include <android/looper.h>

#include <cstdint>
#include <expected>
#include <optional>
#include <variant>

namespace backend::ndk::os {

// A borrowed reference to the native thread Looper. View copies do not acquire
// ownership; core::owned<Looper> releases an explicitly acquired reference.
class [[clang::trivial_abi]] Looper final {
public:
    class [[clang::trivial_abi]] PrepareMode final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr PrepareMode callbacks_only() noexcept {
            return PrepareMode{0};
        }
        [[nodiscard, clang::always_inline]] static constexpr PrepareMode allow_non_callbacks() noexcept {
            return PrepareMode{ALOOPER_PREPARE_ALLOW_NON_CALLBACKS};
        }
        friend constexpr bool operator==(PrepareMode, PrepareMode) noexcept = default;

    private:
        friend class Looper;
        explicit constexpr PrepareMode(int value) noexcept : value_(value) {}
        int value_;
    };

    // The same native event set is used for interests and reported events.
    // Error/hangup/invalid are reported even when only input/output is requested.
    class [[clang::trivial_abi]] Events final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Events none() noexcept { return Events{0}; }
        [[nodiscard, clang::always_inline]] static constexpr Events input() noexcept { return Events{ALOOPER_EVENT_INPUT}; }
        [[nodiscard, clang::always_inline]] static constexpr Events output() noexcept { return Events{ALOOPER_EVENT_OUTPUT}; }
        [[nodiscard, clang::always_inline]] static constexpr Events error() noexcept { return Events{ALOOPER_EVENT_ERROR}; }
        [[nodiscard, clang::always_inline]] static constexpr Events hangup() noexcept { return Events{ALOOPER_EVENT_HANGUP}; }
        [[nodiscard, clang::always_inline]] static constexpr Events invalid() noexcept { return Events{ALOOPER_EVENT_INVALID}; }
        [[nodiscard, clang::always_inline]] constexpr bool contains(Events other) const noexcept {
            return (value_ & other.value_) == other.value_;
        }
        // Diagnostic access preserves event bits unknown to this SDK version.
        [[nodiscard, clang::always_inline]] constexpr int native_bits() const noexcept { return value_; }
        [[nodiscard, clang::always_inline]] friend constexpr Events operator|(Events left, Events right) noexcept {
            return Events{left.value_ | right.value_};
        }
        friend constexpr bool operator==(Events, Events) noexcept = default;

    private:
        friend class Looper;
        explicit constexpr Events(int value) noexcept : value_(value) {}
        int value_;
    };

    class [[clang::trivial_abi]] Status final {
    public:
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_state() noexcept { return Status{Value::invalid_state}; }
        [[nodiscard, clang::always_inline]] static constexpr Status wrong_thread() noexcept { return Status{Value::wrong_thread}; }
        [[nodiscard, clang::always_inline]] static constexpr Status invalid_argument() noexcept { return Status{Value::invalid_argument}; }
        [[nodiscard, clang::always_inline]] static constexpr Status native_failure() noexcept { return Status{Value::native_failure}; }
        friend constexpr bool operator==(Status, Status) noexcept = default;

    private:
        enum class Value : std::uint8_t { invalid_state, wrong_thread, invalid_argument, native_failure };
        explicit constexpr Status(Value value) noexcept : value_(value) {}
        Value value_;
    };

    struct Error final {
        Status code;
        // Present only when a native function returned an integer failure.
        // No errno interpretation: the Looper API does not promise one.
        std::optional<int> native_result;
    };

    struct Wake final {};
    struct Timeout final {};
    struct Callbacks final {};
    struct DescriptorEvent final {
        int descriptor;
        int identifier;
        Events events;
        void* data;
    };
    using PollResult = std::variant<Wake, Timeout, Callbacks, DescriptorEvent>;

    Looper() noexcept = default;
    [[nodiscard, clang::always_inline]] bool valid() const noexcept { return looper_ != nullptr; }
    [[nodiscard, clang::always_inline]] ALooper* native_handle() const noexcept { return looper_; }
    [[nodiscard]] bool is_current_thread() const noexcept;
    void release() noexcept;
    void copy(Looper& source) noexcept;
    void copy_assign(Looper& source) noexcept;

    // Both factories acquire a reference independent of the thread's TLS owner.
    [[nodiscard]] static std::expected<core::owned<Looper>, Error> prepare(PrepareMode mode) noexcept;
    [[nodiscard]] std::expected<core::owned<Looper>, Error> retain() const noexcept;
    [[nodiscard]] static Looper current() noexcept;

    // Descriptors and userdata are borrowed. Re-registering a descriptor replaces
    // its previous registration. Remove it before closing or reusing its number.
    [[nodiscard]] std::expected<void, Error> add_fd(int descriptor, int identifier,
        Events events, void* data) const noexcept;
    [[nodiscard]] std::expected<bool, Error> remove_fd(int descriptor) const noexcept;
    // Only this Looper's thread may poll. Other operations may run on any thread
    // while an owner keeps the Looper alive. Negative native timeouts wait forever.
    [[nodiscard]] std::expected<PollResult, Error> poll_once(int timeout_milliseconds) const noexcept;
    [[nodiscard]] std::expected<void, Error> wake() const noexcept;

private:
    explicit Looper(ALooper* looper) noexcept : looper_(looper) {}
    ALooper* looper_ = nullptr;
};

static_assert(core::Reference<Looper>);
static_assert(sizeof(Looper) == sizeof(ALooper*));
static_assert(backend::contracts::os::Looper::Component<Looper>);

} // namespace backend::ndk::os
