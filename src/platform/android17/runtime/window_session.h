#pragma once

#include "runtime/client_transaction.h"
#include "runtime/graphics_bridge.h"
#include "runtime/input_channel.h"
#include "runtime/platform_binder.h"

#include <functional>
#include <string>

namespace execapp {

// Decodes only the pinned Android 17 window transaction items. It is passed to
// the client transaction parser, which rejects the entire batch on any failure.
void decodeWindowItem(ParcelReader& reader, ClientEvent& event);

class WindowSession {
 public:
  using PostEvent = std::function<void(ClientEvent)>;
  WindowSession(PostEvent post, GraphicsBridge::DrawFrame draw_frame)
      : post_(std::move(post)), draw_frame_(std::move(draw_frame)) {}
  bool create(PlatformBinder& platform, const ClientEvent& launch, std::string* error);
  bool relayout(bool visible, std::string* error);
  bool draw(std::string* error);
  bool resize(const ClientEvent& event, std::string* error);
  void setDrawingEnabled(bool enabled) { drawing_enabled_ = enabled; }
  jl::backend::android17::Provider::Extent extent() const noexcept {
    return {frame_.right - frame_.left, frame_.bottom - frame_.top};
  }
  void remove();
  InputChannel& input() { return input_; }
  bool exists() const { return session_.get() && window_.get(); }

 private:
  static void* onCreate(void* data) { return data; }
  static void onDestroy(void*) {}
  static binder_status_t onWindow(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  static binder_status_t onSessionCallback(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  static binder_status_t onBack(AIBinder*, transaction_code_t, const AParcel*, AParcel*);
  bool finishDrawing(int32_t sequence, std::string* error);

  PostEvent post_;
  GraphicsBridge::DrawFrame draw_frame_;
  ndk::SpAIBinder callback_;
  ndk::SpAIBinder back_callback_;
  ndk::SpAIBinder window_;
  ndk::SpAIBinder session_;
  ndk::SpAIBinder activity_token_;
  InputChannel input_;
  GraphicsBridge graphics_;
  WireRect frame_;
  int32_t sequence_ = 0;
  int32_t sync_sequence_ = -1;
  bool drawing_enabled_ = false;
  bool visible_ = true;
};

}  // namespace execapp

