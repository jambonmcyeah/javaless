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
  WindowSession(PostEvent post, backend::android17::graphics::detail::GraphicsBridge::DrawFrame draw_frame)
      : post_(std::move(post)), draw_frame_(std::move(draw_frame)) {}
  bool create(backend::android17::os::detail::PlatformBinder& platform, const backend::android17::app::detail::ClientEvent& launch, std::string* error);
  bool relayout(bool visible, std::string* error);
  bool draw(std::string* error);
  bool resize(const backend::android17::app::detail::ClientEvent& event, std::string* error);
  void setDrawingEnabled(bool enabled) { drawing_enabled_ = enabled; }
  sdk::graphics::Extent extent() const noexcept {
    return {frame_.right - frame_.left, frame_.bottom - frame_.top};
  }
  void remove();
  InputChannel input() const noexcept { return input_.get(); }
  bool exists() const { return session_.get() && window_.get(); }

 private:
  static void* onCreate(void* data) { return data; }
  static void onDestroy(void*) {}
  static binder_status_t onWindow(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  static binder_status_t onSessionCallback(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  static binder_status_t onBack(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  bool finishDrawing(int32_t sequence, std::string* error);

  PostEvent post_;
  backend::android17::graphics::detail::GraphicsBridge::DrawFrame draw_frame_;
  ::ndk::SpAIBinder callback_;
  ::ndk::SpAIBinder back_callback_;
  ::ndk::SpAIBinder window_;
  ::ndk::SpAIBinder session_;
  ::ndk::SpAIBinder activity_token_;
  core::owned<InputChannel> input_;
  backend::android17::graphics::detail::GraphicsBridge graphics_;
  backend::android17::os::detail::WireRect frame_;
  int32_t sequence_ = 0;
  int32_t sync_sequence_ = -1;
  bool drawing_enabled_ = false;
  bool visible_ = true;
};

}  // namespace backend::android17::view::detail
