#include "backend/android17/view/runtime/window_session.hpp"

#include "backend/android17/os/protocol/framework_protocol.hpp"
#include "backend/android17/app/runtime/framework_calls.hpp"
#include "backend/android17/os/parcel/rect_codec.hpp"
#include "backend/android17/util/log.hpp"

#include <backend/android17/android17.h>
#include <sdk/os/parcel.hpp>

#include <cstdlib>
#include <utility>

#ifndef EXECAPP_USE_CLIENT_SURFACE
#define EXECAPP_USE_CLIENT_SURFACE 1
#endif

namespace backend::android17::view::detail {
namespace {

constexpr int32_t insets_word_count = 4;
constexpr int32_t rounded_corner_word_count = 4;

// Every unframed field follows the source snapshots in protocol/window-sources.
// Do not scan for plausible Binder objects or skip unknown bytes.
void typedRect(backend::android17::os::detail::ParcelReader& r) { if (r.boolean()) (void)r.rect(); }
void rectArray(backend::android17::os::detail::ParcelReader& r) {
  const int32_t count = r.count("Rect array");
  for (int32_t i = 0; i < count; ++i) typedRect(r);
}

void skipDisplayCutout(backend::android17::os::detail::ParcelReader& r) {
  const int32_t variant = r.i32();
  if (variant == -1 || variant == 0) return;
  if (variant != 1) r.fail("unknown DisplayCutout variant");
  typedRect(r); rectArray(r);  // safeInsets and bounds are actual Rect values.
  if (r.boolean()) r.words(insets_word_count);  // waterfallInsets is android.graphics.Insets.
  r.words(5); r.skipString16(); r.words(3);
  const int32_t n = r.count("cutout side overrides");
  if (n > 0) r.words(n);
}

void skipInsetsState(backend::android17::os::detail::ParcelReader& r) {
  (void)r.rect(); skipDisplayCutout(r);
  if (r.boolean()) {  // RoundedCorners.
    const int32_t variant = r.i32();
    if (variant == 1) {
      const auto corners = r.count("RoundedCorner array");
      for (int32_t index = 0; index < corners; ++index) if (r.boolean()) r.words(rounded_corner_word_count);
    }
    else if (variant != 0) r.fail("unknown RoundedCorners variant");
  }
  (void)r.rect();
  if (r.boolean()) { rectArray(r); (void)r.i32(); }  // PrivacyIndicatorBounds.
  if (r.boolean()) {  // DisplayShape, Android 17 (not Android 16's layout).
    (void)r.i32(); r.skipString8(); r.words(2); (void)r.boolean();
    r.skipString8(); r.words(7);
  }
  (void)r.i32();  // InsetsState sequence.
  const int32_t sources = r.count("InsetsState sources", false, 256);
  for (int32_t i = 0; i < sources; ++i) {
    if (!r.boolean()) r.fail("null InsetsSource");
    r.words(2); (void)r.rect(); typedRect(r); (void)r.boolean(); r.words(2);
    rectArray(r);
    const int32_t bounds = r.count("InsetsBoundingRect array");
    for (int32_t j = 0; j < bounds; ++j) if (r.boolean()) r.words(5);
    if (r.boolean()) r.words(insets_word_count);  // Attached android.graphics.Insets.
  }
}

void skipInsetsControls(backend::android17::os::detail::ParcelReader& r) {
  const int32_t count = r.count("InsetsSourceControl array", true, 256);
  for (int32_t i = 0; i < count; ++i) {
    if (!r.boolean()) continue;
    r.words(2);  // id/type.
    if (r.boolean()) {
      std::string error;
      if (!backend::android17::graphics::detail::GraphicsBridge::discardSurfaceControl(r.parcel(), &error)) r.fail(error);
    }
    (void)r.boolean();
    if (r.boolean()) r.words(2);  // Point.
    if (r.boolean()) r.words(insets_word_count);  // android.graphics.Insets hint.
    (void)r.boolean();
    if (r.boolean()) { (void)r.i64(); r.skipString8(); }  // ImeTracker.Token.
  }
  (void)r.i32();  // InsetsSourceControl.Array sequence.
}

struct Layout {
  backend::android17::os::detail::WireRect frame;
  int32_t sync_sequence = -1;
};

Layout readLayout(backend::android17::os::detail::ParcelReader& r) {
  Layout result;
  result.frame = r.rect();  // ClientWindowFrames.
  (void)r.rect(); (void)r.rect(); typedRect(r);
  (void)r.boolean(); r.words(2);  // compatScale, frame seq.
  backend::android17::app::detail::skipConfiguration(r); backend::android17::app::detail::skipConfiguration(r); backend::android17::app::detail::skipConfiguration(r);
  skipInsetsState(r);
  if (r.boolean()) skipInsetsControls(r);
  result.sync_sequence = r.i32();
  if (r.boolean()) backend::android17::app::detail::skipActivityWindowInfo(r);
  (void)r.boolean();
  return result;
}

void writePlainCharSequence(AParcel* p, const char* text = nullptr) {
  backend::android17::os::detail::writeInt(p, 1); backend::android17::os::detail::writeAsciiString8(p, text);
}

bool writeLayoutParams(AParcel* p, const ::ndk::SpAIBinder& token, std::string* error) {
  backend::android17::os::detail::writeInt(p, 1);  // typed LayoutParams present.
  backend::android17::os::detail::writeInt(p, -1); backend::android17::os::detail::writeInt(p, -1);  // MATCH_PARENT.
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0);   // x/y.
  backend::android17::os::detail::writeInt(p, 1);  // TYPE_BASE_APPLICATION, validated by the activity token.
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0);  // public/private flags.
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0);  // soft input/cutout mode.
  backend::android17::os::detail::writeInt(p, 0x33);  // TOP | LEFT.
  backend::android17::os::detail::writeFloat(p, 0); backend::android17::os::detail::writeFloat(p, 0);
  backend::android17::os::detail::writeInt(p, 1); backend::android17::os::detail::writeInt(p, 0);  // RGBA_8888, no window animation.
  backend::android17::os::detail::writeFloat(p, 1); backend::android17::os::detail::writeFloat(p, 0); backend::android17::os::detail::writeLong(p, 0);  // alpha/dim/color.
  backend::android17::os::detail::writeFloat(p, -1); backend::android17::os::detail::writeFloat(p, -1); backend::android17::os::detail::writeInt(p, -1);
  backend::android17::os::detail::writeBinder(p, token); backend::android17::os::detail::writeBinder(p, {}); backend::android17::os::detail::writeString(p, "dev.execapp");
  writePlainCharSequence(p, "Native exec / Binder");
  backend::android17::os::detail::writeInt(p, -1); backend::android17::os::detail::writeFloat(p, 0); backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeFloat(p, 0); backend::android17::os::detail::writeFloat(p, 0);
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0);
  backend::android17::os::detail::writeLong(p, -1);
  const auto parcel = sdk::os::Parcel<backend::android17::Android17Backend>::borrow(
      backend::ndk::os::Parcel::borrow(p));
  const auto surface_insets = parcel.write(backend::android17::os::RectValue{});
  if (!surface_insets) {
    if (error) *error = "LayoutParams.surfaceInsets: " +
        std::string{surface_insets.error().operation()} + " status=" +
        std::to_string(surface_insets.error().code.diagnostic_code());
    return false;
  }
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 1);
  backend::android17::os::detail::writeLong(p, -1); writePlainCharSequence(p); backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeLong(p, -1);
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0);  // insets appearance/behavior.
  backend::android17::os::detail::writeInt(p, 7); backend::android17::os::detail::writeInt(p, 15); backend::android17::os::detail::writeInt(p, 0);  // fit system bars, all sides.
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, 1);
  backend::android17::os::detail::writeInt(p, -1); backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeInt(p, -1);  // providedInsets/forced/rotation params.
  backend::android17::os::detail::writeInt(p, 0); backend::android17::os::detail::writeFloat(p, 0);  // display flags/HDR headroom.
  // A source-pinned feature-flag layout. The alternate is an explicit build
  // variant, never a retry after a potentially mutating addToDisplay call.
#ifndef EXECAPP_TOOLKIT_FRAME_RATE_FIELDS
#define EXECAPP_TOOLKIT_FRAME_RATE_FIELDS 1
#endif
#if EXECAPP_TOOLKIT_FRAME_RATE_FIELDS
  backend::android17::os::detail::writeInt(p, 1); backend::android17::os::detail::writeInt(p, 1);
#endif
  backend::android17::os::detail::writeInt(p, 0);  // renderingHints.
  return true;
}

}  // namespace

void decodeWindowItem(backend::android17::os::detail::ParcelReader& r, backend::android17::app::detail::ClientEvent& event) {
  event.token = r.binder(true);  // WindowStateTransactionItem.mWindow.
  if (event.class_name == "android.app.servertransaction.WindowStateResizeItem") {
    const Layout layout = readLayout(r);
    event.window_bounds = layout.frame;
    event.sync_seq_id = layout.sync_sequence;
    event.report_draw = r.boolean(); event.force_layout = r.boolean();
    event.display_id = r.i32(); (void)r.boolean(); (void)r.boolean();
    event.kind = backend::android17::app::detail::ClientEventKind::WindowResize;
  } else if (event.class_name == "android.app.servertransaction.WindowStateInsetsControlChangeItem") {
    if (r.boolean()) skipInsetsState(r);
    if (r.boolean()) skipInsetsControls(r);
    event.kind = backend::android17::app::detail::ClientEventKind::WindowResize;
    event.report_draw = false;
  } else {
    r.fail("unsupported window transaction " + event.class_name);
  }
  event.payload_complete = true;
}

binder_status_t WindowSession::onSessionCallback(AIBinder*, transaction_code_t,
                                                const AParcel*, AParcel*) {
  return STATUS_OK;  // onAnimatorScaleChanged: this POC has no view animations.
}

binder_status_t WindowSession::onBack(AIBinder* binder, transaction_code_t code,
                                    const AParcel*, AParcel*) {
  // Registered as a plain callback, not an animation callback. Gesture progress
  // and handoff notifications carry no state this demo needs to retain.
  if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::OnBackInvokedCallbackOnBackInvoked)) {
    auto* self = static_cast<WindowSession*>(AIBinder_getUserData(binder));
    backend::android17::app::detail::ClientEvent event;
    event.kind = backend::android17::app::detail::ClientEventKind::WindowResize;
    event.class_name = "back-invoked";
    event.payload_complete = true;
    self->post_(std::move(event));
  }
  return STATUS_OK;
}

binder_status_t WindowSession::onWindow(AIBinder* binder, transaction_code_t code,
                                      const AParcel* input, AParcel*) {
  auto* self = static_cast<WindowSession*>(AIBinder_getUserData(binder));
  try {
    backend::android17::os::detail::ParcelReader r(input);
    backend::android17::app::detail::ClientEvent event;
    event.kind = backend::android17::app::detail::ClientEventKind::WindowResize;
    event.token = self->window_;
    if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowResized)) {
      if (!r.boolean()) r.fail("null resize result");
      const Layout layout = readLayout(r);
      event.window_bounds = layout.frame; event.sync_seq_id = layout.sync_sequence;
      event.report_draw = r.boolean(); event.force_layout = r.boolean();
      event.display_id = r.i32(); (void)r.boolean(); (void)r.boolean();
    } else if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowInsetsControlChanged)) {
      if (r.boolean()) skipInsetsState(r);
      if (r.boolean()) skipInsetsControls(r);
    } else if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowDispatchAppVisibility)) {
      event.class_name = "visibility"; event.on_top = r.boolean();
      event.sync_seq_id = r.i32();
    } else if (code == backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowDispatchGetNewSurface)) {
      event.class_name = "new-surface";
    } else {
      EXECAPP_INFO("event=window_callback_ignored code=%u", code);
      return STATUS_OK;
    }
    if (r.remaining() != 0) r.fail("trailing window callback data");
    event.payload_complete = true;
    self->post_(std::move(event));
    return STATUS_OK;
  } catch (const std::exception& e) {
    EXECAPP_ERROR("event=window_decode_failed code=%u reason=%s", code, e.what());
    backend::android17::app::detail::ClientEvent failure;
    failure.kind = backend::android17::app::detail::ClientEventKind::Unknown;
    failure.class_name = std::string("window callback decode: ") + e.what();
    self->post_(std::move(failure));
    return STATUS_BAD_VALUE;
  }
}

bool WindowSession::create(backend::android17::os::detail::PlatformBinder& platform, const backend::android17::app::detail::ClientEvent& launch, std::string* error) {
  try {
    if (exists()) throw backend::android17::os::detail::WireError("only one native window is supported");
    activity_token_ = launch.token;
    frame_ = launch.window_bounds;
    static const AIBinder_Class* session_class = AIBinder_Class_define(
        "android.view.IWindowSessionCallback", onCreate, onDestroy, onSessionCallback);
    static const AIBinder_Class* window_class = AIBinder_Class_define(
        "android.view.IWindow", onCreate, onDestroy, onWindow);
    static const AIBinder_Class* back_class = AIBinder_Class_define(
        "android.window.IOnBackInvokedCallback", onCreate, onDestroy, onBack);
    callback_ = ::ndk::SpAIBinder(AIBinder_new(session_class, this));
    window_ = ::ndk::SpAIBinder(AIBinder_new(window_class, this));
    back_callback_ = ::ndk::SpAIBinder(AIBinder_new(back_class, this));
    auto manager_binder = platform.service("window", error);
    if (!manager_binder.get()) return false;
    session_ = backend::android17::app::detail::framework::openWindowSession(manager_binder, callback_);
    if (!backend::android17::os::detail::associateRemote(session_, "android.view.IWindowSession", error)) return false;

    backend::android17::os::detail::BinderCall add(session_);
    backend::android17::os::detail::writeBinder(add.input(), window_);
    if (!writeLayoutParams(add.input(), activity_token_, error)) return false;
    backend::android17::os::detail::writeInt(add.input(), 0); backend::android17::os::detail::writeInt(add.input(), launch.display_id); backend::android17::os::detail::writeInt(add.input(), 7);
    add.transact(backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowSessionAddToDisplay));
    backend::android17::os::detail::ParcelReader r(add.reply());
    const int32_t result = r.i32();
    if (result < 0) throw backend::android17::os::detail::WireError("addToDisplay rejected window, result=" + std::to_string(result));
    if (!r.boolean()) throw backend::android17::os::detail::WireError("addToDisplay returned null InputChannel");
    if (!input_.readFromParcel(r.parcel(), error)) return false;
    if (!r.boolean()) throw backend::android17::os::detail::WireError("addToDisplay returned null WindowRelayoutResult");
    const Layout layout = readLayout(r);
    if (layout.frame.right > layout.frame.left && layout.frame.bottom > layout.frame.top) frame_ = layout.frame;
    sync_sequence_ = layout.sync_sequence;
    if (r.remaining() != 0) r.fail("trailing addToDisplay response");
    backend::android17::os::detail::BinderCall back(session_);
    backend::android17::os::detail::writeBinder(back.input(), window_); backend::android17::os::detail::writeInt(back.input(), 1);
    backend::android17::os::detail::writeBinder(back.input(), back_callback_);
    backend::android17::os::detail::writeInt(back.input(), 0);  // PRIORITY_DEFAULT.
    backend::android17::os::detail::writeInt(back.input(), 0);  // isAnimationCallback=false.
    backend::android17::os::detail::writeInt(back.input(), 0);  // OVERRIDE_UNDEFINED.
    back.transact(backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowSessionSetOnBackInvokedCallbackInfo), true);
    EXECAPP_INFO("event=window_added display=%d result=%d input_fd=%d", launch.display_id, result, input_.fd());
    return relayout(true, error);
  } catch (const std::exception& e) { *error = e.what(); return false; }
}

bool WindowSession::relayout(bool visible, std::string* error) {
  try {
    const int width = frame_.right - frame_.left;
    const int height = frame_.bottom - frame_.top;
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) throw backend::android17::os::detail::WireError("invalid window bounds");
    backend::android17::os::detail::BinderCall call(session_);
    backend::android17::os::detail::writeBinder(call.input(), window_); backend::android17::os::detail::writeInt(call.input(), 0);  // unchanged LayoutParams.
    backend::android17::os::detail::writeInt(call.input(), width); backend::android17::os::detail::writeInt(call.input(), height);
    backend::android17::os::detail::writeInt(call.input(), visible ? 0 : 8); backend::android17::os::detail::writeInt(call.input(), 0);
    backend::android17::os::detail::writeInt(call.input(), ++sequence_); backend::android17::os::detail::writeInt(call.input(), sync_sequence_);
#if EXECAPP_USE_CLIENT_SURFACE
    // With Android 17's useClientSurface flag, WMS never creates an out surface.
    // Match ViewRootImpl: supply our own layer via relayout2 and let WMS attach
    // it to the window. A null result from the old method is not a visibility
    // retry signal and must not be interpreted as a changed Parcel layout.
    if (visible) {
      if (!graphics_.createClientSurface(error)) return false;
      backend::android17::os::detail::writeInt(call.input(), 1);
      if (!graphics_.writeClientSurface(call.input(), error)) return false;
    } else {
      backend::android17::os::detail::writeInt(call.input(), 0);
    }
    call.transact(backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowSessionRelayout2));
#else
    call.transact(backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowSessionRelayout));
#endif
    backend::android17::os::detail::ParcelReader r(call.reply());
    const int32_t result = r.i32();
    if (r.boolean()) {
      const Layout layout = readLayout(r); frame_ = layout.frame; sync_sequence_ = layout.sync_sequence;
    }
    visible_ = visible;
#if EXECAPP_USE_CLIENT_SURFACE
    if (!visible) graphics_.reset();
#else
    if (r.boolean()) {
      if (visible) {
        if (!graphics_.readSurfaceControl(r.parcel(), error)) return false;
      } else if (!backend::android17::graphics::detail::GraphicsBridge::discardSurfaceControl(r.parcel(), error)) return false;
    } else if (visible) throw backend::android17::os::detail::WireError("visible relayout returned no SurfaceControl");
#endif
    if (r.remaining() != 0) r.fail("trailing relayout response");
    EXECAPP_INFO("event=window_relayout visible=%d width=%d height=%d flags=%d sync=%d client_surface=%d",
                 visible, frame_.right - frame_.left, frame_.bottom - frame_.top, result, sync_sequence_,
                 EXECAPP_USE_CLIENT_SURFACE);
    return !visible || draw(error);
  } catch (const std::exception& e) { *error = e.what(); return false; }
}

bool WindowSession::finishDrawing(int32_t sequence, std::string* error) {
  try {
    backend::android17::os::detail::BinderCall call(session_);
    backend::android17::os::detail::writeBinder(call.input(), window_); backend::android17::os::detail::writeInt(call.input(), 0); backend::android17::os::detail::writeInt(call.input(), sequence);
    call.transact(backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowSessionFinishDrawing), true);
    return true;
  } catch (const std::exception& e) { *error = e.what(); return false; }
}

bool WindowSession::draw(std::string* error) {
  if (!visible_ || !drawing_enabled_) return true;
  if (!graphics_.draw(frame_.right - frame_.left, frame_.bottom - frame_.top, draw_frame_, error)) return false;
  if (!finishDrawing(sync_sequence_, error)) return false;
  EXECAPP_INFO("event=frame_submitted width=%d height=%d",
               frame_.right - frame_.left, frame_.bottom - frame_.top);
  return true;
}

bool WindowSession::resize(const backend::android17::app::detail::ClientEvent& event, std::string* error) {
  if (event.token.get() != window_.get()) { *error = "window event targets an unknown window"; return false; }
  if (event.class_name == "visibility") return relayout(event.on_top, error);
  if (event.class_name == "new-surface") return relayout(visible_, error);
  if (event.window_bounds.right > event.window_bounds.left && event.window_bounds.bottom > event.window_bounds.top) {
    frame_ = event.window_bounds; sync_sequence_ = event.sync_seq_id;
  }
  return !event.report_draw || draw(error);
}

void WindowSession::remove() {
  if (!exists()) return;
  try {
    backend::android17::os::detail::BinderCall call(session_); backend::android17::os::detail::writeBinder(call.input(), window_);
    call.transact(backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::WindowSessionRemove));
  } catch (const std::exception& e) { EXECAPP_ERROR("event=window_remove_failed reason=%s", e.what()); }
  input_.reset();
  graphics_.reset();
  drawing_enabled_ = false;
  visible_ = false;
  // Callback objects stay alive until this process exits: a Binder dispatch may
  // still refer to this WindowSession while the system releases its references.
  session_ = {};
}

}  // namespace backend::android17::view::detail
