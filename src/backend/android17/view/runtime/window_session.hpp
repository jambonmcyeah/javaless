#pragma once

#include "backend/android17/app/runtime/client_transaction.hpp"
#include "backend/android17/graphics/runtime/graphics_bridge.hpp"
#include <backend/android17/view/input_channel.hpp>
#include "backend/android17/os/runtime/platform_binder.hpp"

#include <functional>
#include <string>

namespace backend::android17::view::detail {

// Decodes only the pinned Android 17 window transaction items. It is passed to
// the client transaction parser, which rejects the entire batch on any failure.
void decodeWindowItem(backend::android17::os::detail::ParcelReader& reader, backend::android17::app::detail::ClientEvent& event);

class WindowSession {
 public:
  using PostEvent = std::function<void(backend::android17::app::detail::ClientEvent)>;
  explicit WindowSession(PostEvent post) noexcept : post_(std::move(post)) {}
  bool create(backend::android17::os::detail::PlatformBinder& platform, const backend::android17::app::detail::ClientEvent& launch, std::string* error);
  bool relayout(bool visible, std::string* error);
  bool resize(const backend::android17::app::detail::ClientEvent& event, std::string* error);
  core::semantic::Extent extent() const noexcept { return extent_; }
  bool visible() const noexcept { return visible_; }
  bool take_draw_request() noexcept { return std::exchange(draw_requested_, false); }
  backend::ndk::view::SurfaceControl surface_control() const noexcept { return graphics_.surface_control(); }
  [[nodiscard]] std::expected<void, core::semantic::Error<>> acknowledge_frame() const noexcept;
  void remove();
  InputChannel input() const noexcept { return input_.get(); }
  bool exists() const noexcept { return session_.get() && window_.get(); }

 private:
  static void* onCreate(void* data) { return data; }
  static void onDestroy(void*) {}
  static binder_status_t onWindow(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  static binder_status_t onSessionCallback(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  static binder_status_t onBack(AIBinder*, transaction_code_t, const AParcel*, AParcel*);

  PostEvent post_;
  ::ndk::SpAIBinder callback_;
  ::ndk::SpAIBinder back_callback_;
  ::ndk::SpAIBinder window_;
  ::ndk::SpAIBinder session_;
  ::ndk::SpAIBinder activity_token_;
  core::owned<InputChannel> input_;
  backend::android17::graphics::detail::GraphicsBridge graphics_;
  core::semantic::Extent extent_{};
  int32_t sequence_ = 0;
  int32_t sync_sequence_ = -1;
  std::uint32_t finish_drawing_code_ = 0;
  bool draw_requested_ = false;
  bool visible_ = true;
};

}  // namespace backend::android17::view::detail
