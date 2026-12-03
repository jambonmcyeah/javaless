#pragma once

#include "backend/android17/os/parcel/parcel_reader.hpp"

#include <map>
#include <string>
#include <vector>

namespace backend::android17::app::detail {

void skipConfiguration(backend::android17::os::detail::ParcelReader& reader, backend::android17::os::detail::WireRect* window_bounds = nullptr);
void skipActivityWindowInfo(backend::android17::os::detail::ParcelReader& reader, backend::android17::os::detail::WireRect* task_bounds = nullptr);

enum class ClientEventKind {
  Launch, Start, Resume, Pause, Stop, Destroy, TopResumed, WindowResize, WindowInsets, Unknown
};

struct ClientEvent {
  ClientEventKind kind = ClientEventKind::Unknown;
  std::string class_name;
  ::ndk::SpAIBinder token;
  ::ndk::SpAIBinder activity_client_controller;
  backend::android17::os::detail::WireRect window_bounds;
  backend::android17::os::detail::WireRect task_bounds;
  int32_t ident = 0;
  int32_t display_id = 0;
  int32_t device_id = 0;
  int32_t proc_state = 0;
  int32_t sync_seq_id = 0;
  bool forward = false;
  bool compat_fake_focus = false;
  bool finished = false;
  bool user_leaving = false;
  bool dont_report = false;
  bool auto_entering_pip = false;
  bool on_top = false;
  bool report_draw = false;
  bool force_layout = false;
  bool payload_complete = false;
};

struct DecodeResult {
  bool complete = false;
  std::string error;
  std::vector<ClientEvent> events;
  int32_t consumed_bytes = 0;
  // Only meaningful on success. Both official feature-flag layouts are supported.
  bool intent_creator_token_layout = true;
};

struct BindServicesResult {
  // Only the documented prefix through the service map is decoded. The
  // remaining configuration/font/shared-memory arguments are not consumed.
  bool prefix_complete = false;
  // On failure, includes the semantic field, absolute Parcel offsets, and a
  // bounded window of ordinary int32 words. Successful decodes leave it empty.
  std::string error;
  std::map<std::string, ::ndk::SpAIBinder> services;
  int32_t consumed_bytes = 0;
};

// Extract the service capabilities explicitly passed by system_server in
// IApplicationThread.bindApplication. The map owns strong Binder references;
// no reference into the incoming Parcel survives. Restore the entry position.
// Installed bootstrap reader programs define ApplicationInfo/Configuration;
// the pinned codecs are used only when no adaptive layouts were installed.
BindServicesResult decodeBindApplicationServices(const AParcel* parcel);

// The Parcel must be positioned immediately after IApplicationThread's interface
// header, before scheduleTransaction's typed ClientTransaction presence integer.
// A successful decode consumes the complete argument. On failure, events can
// contain an observed launch prefix; NEVER execute events unless complete==true.
// The entry position is restored before returning, so diagnostics can inspect it.
// Hook receives the position at the window item's base IWindow Binder, after
// its Parcelable class name. It must consume its complete exact wire payload.
using WindowItemDecoder = void (*)(backend::android17::os::detail::ParcelReader&, ClientEvent&);
DecodeResult decodeClientTransaction(const AParcel* parcel,
                                    WindowItemDecoder window_decoder = nullptr);

const char* clientEventName(ClientEventKind kind);

}  // namespace backend::android17::app::detail
