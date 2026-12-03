#include "runtime/activity/activity_restart.hpp"

#include "common/framework/framework_protocol.hpp"
#include "runtime/parcel/parcel_reader.hpp"
#include "runtime/binder/platform_binder.hpp"

#ifndef EXECAPP_INTENT_CREATOR_TOKEN_FIELD
#define EXECAPP_INTENT_CREATOR_TOKEN_FIELD 1
#endif

static_assert(EXECAPP_INTENT_CREATOR_TOKEN_FIELD == 0 ||
              EXECAPP_INTENT_CREATOR_TOKEN_FIELD == 1,
              "Intent creator-token layout must be 0 or 1");

namespace execapp {
namespace {

constexpr const char* kPackage = "dev.execapp";
constexpr const char* kActivity = "android.app.NativeActivity";
constexpr int32_t kNewTaskClearTask = 0x10008000;

void writeRestartIntent(AParcel* parcel) {
  // Exact Intent.writeToParcel layout from android-17.0.0_r1, not a stable
  // public NDK parcelable. ComponentName uses String16; Intent uses String8.
  writeInt(parcel, 1);  // AIDL writeTypedObject(Intent): present.
  writeAsciiString8(parcel, "android.intent.action.MAIN");
  writeInt(parcel, 0);  // Uri.NULL_TYPE_ID.
  writeAsciiString8(parcel, nullptr);  // MIME type.
  writeAsciiString8(parcel, nullptr);  // Identifier.
  writeInt(parcel, kNewTaskClearTask);
  writeInt(parcel, 0);  // Extended intent flags.
  writeAsciiString8(parcel, nullptr);  // Optional package constraint.
  writeString(parcel, kPackage);      // ComponentName package (String16).
  writeString(parcel, kActivity);     // ComponentName class (String16).
  writeInt(parcel, 0);  // No source bounds.
  writeInt(parcel, 0);  // No categories; the component is explicit.
  writeInt(parcel, 0);  // No selector.
  writeInt(parcel, 0);  // No ClipData.
  writeInt(parcel, -2); // UserHandle.USER_CURRENT content user hint.
  writeInt(parcel, -1); // Intent.writeBundle(null): absent Bundle length.
  writeInt(parcel, 0);  // No original Intent.
#if EXECAPP_INTENT_CREATOR_TOKEN_FIELD
  // android.security.prevent_intent_redirect is enabled/read-only on the
  // tested API 37.0 image. With that flag, Intent writes this final marker even
  // when CreatorTokenInfo is null. The server supplies any required creator
  // attribution itself. This is a pinned build layout, never a mutation retry.
  writeInt(parcel, 0);
#endif
}

}  // namespace

int32_t requestOwnActivityRestart(const PlatformBinder& platform,
                                  const ndk::SpAIBinder& application_thread) {
  if (!application_thread.get()) throw WireError("activity restart: null application thread");
  std::string error;
  const auto service = platform.service("activity_task", &error);
  if (!service.get()) throw WireError("activity restart: " + error);
  // Use the same descriptor association as all other native framework calls;
  // the transaction number comes from the installed bootstrap snapshot.
  if (!associateRemote(service, "android.app.IActivityTaskManager", &error))
    throw WireError("activity restart: " + error);

  BinderCall call(service);
  AParcel* parcel = call.input();
  writeBinder(parcel, application_thread);
  writeString(parcel, kPackage);
  writeNullString(parcel);  // callingFeatureId.
  writeRestartIntent(parcel);
  writeNullString(parcel);  // resolvedType.
  writeBinder(parcel, {});  // resultTo.
  writeNullString(parcel);  // resultWho.
  writeInt(parcel, -1);     // requestCode: no activity result requested.
  writeInt(parcel, 0);      // startFlags, distinct from Intent flags above.
  writeInt(parcel, 0);      // Typed ProfilerInfo: absent.
  writeInt(parcel, 0);      // Typed options Bundle: absent.
  call.transact(FrameworkCode(FrameworkMethod::ActivityTaskManagerStartActivity));
  ParcelReader reply(call.reply());
  const int32_t result = reply.i32();
  if (reply.remaining()) reply.fail("activity restart: trailing startActivity reply");
  return result;
}

}  // namespace execapp
