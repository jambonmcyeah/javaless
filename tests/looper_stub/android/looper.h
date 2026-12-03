#pragma once

// Controlled host fixture for the NDK 30 Looper calls used by this component.
// It models ownership, thread association and return values, not Android's
// event delivery. Production is also compiled against genuine NDK headers.
struct ALooper;

inline constexpr int ALOOPER_PREPARE_ALLOW_NON_CALLBACKS = 1 << 0;
inline constexpr int ALOOPER_POLL_WAKE = -1;
inline constexpr int ALOOPER_POLL_CALLBACK = -2;
inline constexpr int ALOOPER_POLL_TIMEOUT = -3;
inline constexpr int ALOOPER_POLL_ERROR = -4;
inline constexpr int ALOOPER_EVENT_INPUT = 1 << 0;
inline constexpr int ALOOPER_EVENT_OUTPUT = 1 << 1;
inline constexpr int ALOOPER_EVENT_ERROR = 1 << 2;
inline constexpr int ALOOPER_EVENT_HANGUP = 1 << 3;
inline constexpr int ALOOPER_EVENT_INVALID = 1 << 4;

using ALooper_callbackFunc = int (*)(int descriptor, int events, void* data);

extern "C" {
ALooper* ALooper_forThread() noexcept;
ALooper* ALooper_prepare(int options) noexcept;
void ALooper_acquire(ALooper* looper) noexcept;
void ALooper_release(ALooper* looper) noexcept;
int ALooper_pollOnce(int timeout_ms, int* descriptor, int* events, void** data) noexcept;
void ALooper_wake(ALooper* looper) noexcept;
int ALooper_addFd(ALooper* looper, int descriptor, int identifier, int events,
                 ALooper_callbackFunc callback, void* data) noexcept;
int ALooper_removeFd(ALooper* looper, int descriptor) noexcept;
}
