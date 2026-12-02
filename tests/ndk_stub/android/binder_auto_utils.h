#pragma once

#include <android/binder_parcel.h>
#include <utility>

namespace ndk {
// Own the reference returned by AParcel_readStrongBinder, matching the NDK
// wrapper's adopt/copy/move semantics. This lets failures test reference release.
class SpAIBinder {
 public:
  SpAIBinder() = default;
  explicit SpAIBinder(AIBinder* binder) : binder_(binder) {}
  SpAIBinder(const SpAIBinder& other) : binder_(other.binder_) {
    AIBinder_incStrong(binder_);
  }
  SpAIBinder(SpAIBinder&& other) noexcept : binder_(std::exchange(other.binder_, nullptr)) {}
  SpAIBinder& operator=(SpAIBinder other) noexcept {
    std::swap(binder_, other.binder_);
    return *this;
  }
  ~SpAIBinder() { AIBinder_decStrong(binder_); }
  AIBinder* get() const { return binder_; }

 private:
  AIBinder* binder_ = nullptr;
};
}  // namespace ndk
