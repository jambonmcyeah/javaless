#include "backend/android17/app/runtime/activity_restart.hpp"

#include "backend/android17/os/protocol/framework_protocol.hpp"
#include "backend/android17/os/parcel/parcel_reader.hpp"
#include "backend/android17/os/runtime/platform_binder.hpp"

#ifndef EXECAPP_INTENT_CREATOR_TOKEN_FIELD
#define EXECAPP_INTENT_CREATOR_TOKEN_FIELD 1
#endif

static_assert(EXECAPP_INTENT_CREATOR_TOKEN_FIELD == 0 ||
              EXECAPP_INTENT_CREATOR_TOKEN_FIELD == 1,
              "Intent creator-token layout must be 0 or 1");

namespace backend::android17::app::detail {
namespace {

constexpr const char* kPackage = "dev.execapp";
constexpr const char* kActivity = "android.app.NativeActivity";
constexpr int32_t kNewTaskClearTask = 0x10008000;

void writeRestartIntent(AParcel* parcel) {
  // Exact Intent.writeToParcel layout from android-17.0.0_r1, not a stable
  // public NDK parcelable. ComponentName uses String16; Intent uses String8.
  backend::android17::os::detail::writeInt(parcel, 1);  // AIDL writeTypedObject(Intent): present.
  backend::android17::os::detail::writeAsciiString8(parcel, "android.intent.action.MAIN");
  backend::android17::os::detail::writeInt(parcel, 0);  // Uri.NULL_TYPE_ID.
  backend::android17::os::detail::writeAsciiString8(parcel, nullptr);  // MIME type.
  backend::android17::os::detail::writeAsciiString8(parcel, nullptr);  // Identifier.
  backend::android17::os::detail::writeInt(parcel, kNewTaskClearTask);
  backend::android17::os::detail::writeInt(parcel, 0);  // Extended intent flags.
  backend::android17::os::detail::writeAsciiString8(parcel, nullptr);  // Optional package constraint.
  backend::android17::os::detail::writeString(parcel, kPackage);      // ComponentName package (String16).
  backend::android17::os::detail::writeString(parcel, kActivity);     // ComponentName class (String16).
  backend::android17::os::detail::writeInt(parcel, 0);  // No source bounds.
  backend::android17::os::detail::writeInt(parcel, 0);  // No categories; the component is explicit.
  backend::android17::os::detail::writeInt(parcel, 0);  // No selector.
  backend::android17::os::detail::writeInt(parcel, 0);  // No ClipData.
  backend::android17::os::detail::writeInt(parcel, -2); // UserHandle.USER_CURRENT content user hint.
  backend::android17::os::detail::writeInt(parcel, -1); // Intent.writeBundle(null): absent Bundle length.
  backend::android17::os::detail::writeInt(parcel, 0);  // No original Intent.
#if EXECAPP_INTENT_CREATOR_TOKEN_FIELD
  // android.security.prevent_intent_redirect is enabled/read-only on the
  // tested API 37.0 image. With that flag, Intent writes this final marker even
  // when CreatorTokenInfo is null. The server supplies any required creator
  // attribution itself. This is a pinned build layout, never a mutation retry.
  backend::android17::os::detail::writeInt(parcel, 0);
#endif
}

}  // namespace

int32_t requestOwnActivityRestart(const backend::android17::os::detail::PlatformBinder& platform,
                                  const ::ndk::SpAIBinder& application_thread) {
  if (!application_thread.get()) throw backend::android17::os::detail::WireError("activity restart: null application thread");
  std::string error;
  const auto service = platform.service("activity_task", &error);
  if (!service.get()) throw backend::android17::os::detail::WireError("activity restart: " + error);
  // Use the same descriptor association as all other native framework calls;
  // the transaction number comes from the installed bootstrap snapshot.
  if (!backend::android17::os::detail::associateRemote(service, "android.app.IActivityTaskManager", &error))
    throw backend::android17::os::detail::WireError("activity restart: " + error);

  backend::android17::os::detail::BinderCall call(service);
  AParcel* parcel = call.input();
  backend::android17::os::detail::writeBinder(parcel, application_thread);
  backend::android17::os::detail::writeString(parcel, kPackage);
  backend::android17::os::detail::writeNullString(parcel);  // callingFeatureId.
  writeRestartIntent(parcel);
  backend::android17::os::detail::writeNullString(parcel);  // resolvedType.
  backend::android17::os::detail::writeBinder(parcel, {});  // resultTo.
  backend::android17::os::detail::writeNullString(parcel);  // resultWho.
  backend::android17::os::detail::writeInt(parcel, -1);     // requestCode: no activity result requested.
  backend::android17::os::detail::writeInt(parcel, 0);      // startFlags, distinct from Intent flags above.
  backend::android17::os::detail::writeInt(parcel, 0);      // Typed ProfilerInfo: absent.
  backend::android17::os::detail::writeInt(parcel, 0);      // Typed options Bundle: absent.
  call.transact(backend::android17::os::detail::FrameworkCode(backend::android17::os::detail::FrameworkMethod::ActivityTaskManagerStartActivity));
  backend::android17::os::detail::ParcelReader reply(call.reply());
  const int32_t result = reply.i32();
  if (reply.remaining()) reply.fail("activity restart: trailing startActivity reply");
  return result;
}

}  // namespace backend::android17::app::detail
