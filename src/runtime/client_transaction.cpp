#include "runtime/client_transaction.h"

#include <algorithm>
#include <utility>

namespace execapp {

void skipConfiguration(ParcelReader& r, WireRect* window_bounds) {
  // Configuration.writeToParcel + WindowConfiguration.writeToParcel, Android 17 r1.
  r.words(3);  // fontScale, mcc, mnc
  if (r.boolean()) r.skipString8();  // typed LocaleList
  r.words(18);  // userSetLocale through compatSmallestScreenWidthDp
  const WireRect bounds = r.rect();
  if (window_bounds) *window_bounds = bounds;
  if (r.boolean()) (void)r.rect();  // appBounds
  (void)r.rect();  // maxBounds
  r.words(5);  // windowingMode, activityType, alwaysOnTop, rotation, displayRotation
  r.words(4);  // assetsSeq, seq, fontWeightAdjustment, grammaticalGender
}

void skipActivityWindowInfo(ParcelReader& r, WireRect* task_bounds) {
  (void)r.boolean();  // embedded
  const WireRect bounds = r.rect();
  if (task_bounds) *task_bounds = bounds;
  (void)r.rect();  // taskFragmentBounds
}

namespace {

void skipPlainCharSequence(ParcelReader& r) {
  // TextUtils.writeToParcel, *without* an AIDL typed-object presence wrapper.
  if (r.i32() != 1) r.fail("Spanned CharSequence is outside this POC's wire subset");
  r.skipString8();
}

void skipPackageItemInfo(ParcelReader& r) {
  r.strings8(2);  // name, packageName
  r.words(1);  // labelRes
  skipPlainCharSequence(r);
  r.words(2);  // icon, logo
  r.skipBundle();
  r.words(2);  // banner, showUserIcon
  (void)r.boolean();  // archived
}

void skipApplicationInfo(ParcelReader& r) {
  // ApplicationInfo is squashable. A nonzero offset must reference an actual,
  // previously decoded ApplicationInfo body in this same Parcel.
  const int32_t relative = r.i32();
  const int32_t body_position = r.position();
  if (relative != 0) {
    if (relative < 0 || relative > body_position || (relative & 3) != 0 ||
        !r.parsed_application_info_positions.count(body_position - relative)) {
      r.fail("invalid/unseen squashed ApplicationInfo reference");
    }
    return;
  }
  skipPackageItemInfo(r);
  r.strings8(4);  // taskAffinity, permission, processName, className
  r.words(7);  // theme/flags/privateFlags/privateFlagsExt + width limits
  if (r.boolean()) { (void)r.i64(); (void)r.i64(); }  // storageUuid
  r.strings8(4);  // scan/source/public dirs
  r.stringArray8(); r.stringArray8(); r.stringArray8();  // split names/source/public
  r.requireEmptyList("ApplicationInfo.splitDependencies");
  r.strings8(3);  // native library directories
  (void)r.boolean();  // nativeLibraryRootRequiresIsa
  r.strings8(2);  // ABIs
  r.stringArray8(); r.stringArray8();  // resourceDirs, overlayPaths
  r.strings8(2);  // seInfo, seInfoUser
  r.stringArray8();  // sharedLibraryFiles
  r.requireEmptyList("ApplicationInfo.sharedLibraryInfos");
  r.requireEmptyList("ApplicationInfo.optionalSharedLibraryInfos");
  r.strings8(3);  // data directories
  r.words(4);  // uid, pccUid, minSdkVersion, targetSdkVersion
  (void)r.i64();  // version
  r.words(3);  // enabled, enabledSetting, installLocation
  r.strings8(2);  // manageSpaceActivityName, backupAgentName
  r.words(5);  // backup process, description, UI, full backup, extraction rules
  (void)r.boolean();  // crossProfile
  r.words(3);  // network security config, category, target sandbox
  r.skipString8();  // classLoaderName
  r.stringArray8();  // splitClassLoaderNames
  r.words(1);  // compileSdkVersion
  r.strings8(2);  // compileSdkVersionCodename, appComponentFactory
  r.words(4);  // icon, round icon, hidden API policy, hiddenUntilInstalled
  r.strings8(3);  // zygote preload name/library/function
  r.words(3);  // GWP-ASan, MTE, nativeHeapZeroInitialized
  const int32_t raw_storage_access = r.i32();  // Parcelling.BuiltIn.ForBoolean
  if (raw_storage_access < -1 || raw_storage_access > 1) r.fail("invalid nullable Boolean");
  (void)r.i64();  // createTimestamp
  const int32_t process_classes = r.count("process-class map", false);
  for (int32_t i = 0; i < process_classes; ++i) {
    r.skipString16(); r.skipString16();
  }
  r.words(3);  // locale config, cross UID activity switch, page size flags
  (void)r.boolean(); (void)r.boolean();  // app lock supported/enabled
  r.requireEmptyList("ApplicationInfo.unalignedNativeLibraries");
  r.stringArray16();  // known embedding certificate set
  r.parsed_application_info_positions.insert(body_position);
}

void skipComponentInfo(ParcelReader& r) {
  // Android 17 ComponentInfo no longer serializes PackageItemInfo verbatim.
  r.skipString8();  // name
  const uint32_t flags = static_cast<uint32_t>(r.i32());
  if (flags & ~uint32_t{0x7ff}) r.fail("unknown ComponentInfo inheritance flags");
  if (!(flags & (1U << 4))) r.skipString8();  // package
  if (!(flags & (1U << 7))) r.words(1);  // labelRes
  skipPlainCharSequence(r);
  if (!(flags & (1U << 8))) r.words(1);  // icon
  if (!(flags & (1U << 9))) r.words(1);  // logo
  if (!(flags & (1U << 6))) r.skipBundle();
  if (!(flags & (1U << 10))) r.words(1);  // banner
  r.words(1);  // showUserIcon
  skipApplicationInfo(r);
  if (!(flags & (1U << 5))) r.skipString8();  // processName
  r.skipString8();  // splitName
  r.stringArray8();  // attributionTags
  r.words(1);  // descriptionRes
}

void skipActivityInfo(ParcelReader& r) {
  skipComponentInfo(r);
  r.words(3);  // theme, launchMode, documentLaunchMode
  r.strings8(4);  // permission, taskAffinity, targetActivity, launchToken
  r.words(6);  // flags/privateFlags/orientation/configChanges/softInputMode/uiOptions
  r.skipString8();  // parentActivityName
  r.words(3);  // persistableMode, maxRecents, lockTaskLaunchMode
  if (r.boolean()) {
    r.words(11);  // WindowLayout integer/float dimensions and gravity
    r.skipString8();  // windowLayoutAffinity
  }
  r.words(1);  // resizeMode
  r.skipString8();  // requestedVrComponent
  r.words(4);  // rotationAnimation, colorMode, max/min aspect ratios
  (void)r.boolean();  // supportsSizeChanges
  r.stringArray16();  // known embedding certificate set
  r.skipString8();  // requiredDisplayCategory
  r.words(1);  // requireContentUriPermissionFromCaller
}

void skipIntent(ParcelReader& r, bool creator_token_layout, int depth = 0) {
  if (depth > 8) r.fail("Intent nesting exceeds POC limit");
  r.skipString8();  // action
  const int32_t uri_type = r.i32();
  if (uri_type < 0 || uri_type > 3) r.fail("unknown Uri kind");
  if (uri_type != 0) r.skipString8();  // Android 17 all Uri kinds use String8
  r.strings8(2);  // type, identifier
  r.words(2);  // flags, extendedFlags
  r.skipString8();  // package
  if (r.skipString16()) r.skipString16();  // nullable ComponentName
  if (r.boolean()) (void)r.rect();
  r.strings8(r.count("Intent categories", false));
  if (r.boolean()) skipIntent(r, creator_token_layout, depth + 1);  // selector
  r.requireNull("Intent.clipData");
  r.words(1);  // contentUserHint
  r.skipBundle();
  if (r.boolean()) skipIntent(r, creator_token_layout, depth + 1);  // originalIntent
  if (creator_token_layout && r.boolean()) {
    (void)r.binder();
    const int32_t keys = r.count("nested Intent keys", false);
    for (int32_t i = 0; i < keys; ++i) {
      r.words(1); r.skipString8(); r.words(1);
    }
  }
}

void readLaunch(ParcelReader& r, ClientEvent& event, bool creator_token_layout) {
  event.token = r.binder(true);
  event.ident = r.i32();
  if (!r.boolean()) r.fail("null launch Configuration");
  skipConfiguration(r, &event.window_bounds);
  if (!r.boolean()) r.fail("null launch override Configuration");
  WireRect override_bounds;
  skipConfiguration(r, &override_bounds);
  if (override_bounds.right > override_bounds.left &&
      override_bounds.bottom > override_bounds.top) event.window_bounds = override_bounds;
  event.device_id = r.i32();
  r.skipString16();  // referrer
  (void)r.binder();  // voiceInteractor
  event.proc_state = r.i32();
  r.skipBundle(); r.skipBundle();  // saved state, persistent state
  r.requireEmptyList("LaunchActivityItem.pendingResults");
  r.requireEmptyList("LaunchActivityItem.pendingNewIntents");
  r.requireNull("LaunchActivityItem.sceneTransitionInfo");
  event.forward = r.boolean();
  r.requireNull("LaunchActivityItem.profilerInfo");
  (void)r.binder();  // assistToken
  event.activity_client_controller = r.binder();
  (void)r.binder();  // shareable token
  (void)r.boolean();  // launchedFromBubble
  (void)r.binder();  // taskFragmentToken
  (void)r.binder();  // initialCallerInfoAccessToken
  if (!r.boolean()) r.fail("null ActivityWindowInfo");
  skipActivityWindowInfo(r, &event.task_bounds);
  event.display_id = r.i32();
  if (!r.boolean()) r.fail("null launch Intent");
  skipIntent(r, creator_token_layout);
  if (!r.boolean()) r.fail("null launch ActivityInfo");
  skipActivityInfo(r);
}

DecodeResult decodeVariant(const AParcel* parcel, bool creator_token_layout,
                           WindowItemDecoder window_decoder) {
  DecodeResult result;
  result.intent_creator_token_layout = creator_token_layout;
  ParcelReader r(parcel);
  const int32_t start = r.position();
  try {
    if (!r.boolean()) r.fail("null ClientTransaction");
    const int32_t count = r.count("ClientTransaction item count", false, 128);
    for (int32_t i = 0; i < count; ++i) {
      result.events.emplace_back();
      ClientEvent& event = result.events.back();
      event.class_name = r.string16();
      const std::string prefix = "android.app.servertransaction.";
      if (event.class_name.compare(0, prefix.size(), prefix) != 0)
        r.fail("unexpected Parcelable class " + event.class_name);
      const std::string kind = event.class_name.substr(prefix.size());
      if (kind == "LaunchActivityItem") {
        event.kind = ClientEventKind::Launch;
        readLaunch(r, event, creator_token_layout);
      } else if (kind == "ResumeActivityItem") {
        event.kind = ClientEventKind::Resume;
        event.token = r.binder(true);
        event.proc_state = r.i32();
        event.forward = r.boolean();
        event.compat_fake_focus = r.boolean();
      } else if (kind == "PauseActivityItem") {
        event.kind = ClientEventKind::Pause;
        event.token = r.binder(true);
        event.finished = r.boolean();
        event.user_leaving = r.boolean();
        event.dont_report = r.boolean();
        event.auto_entering_pip = r.boolean();
      } else if (kind == "StopActivityItem") {
        event.kind = ClientEventKind::Stop;
        event.token = r.binder(true);
      } else if (kind == "DestroyActivityItem") {
        event.kind = ClientEventKind::Destroy;
        event.token = r.binder(true);
        event.finished = r.boolean();
      } else if (kind == "TopResumedActivityChangeItem") {
        event.kind = ClientEventKind::TopResumed;
        event.token = r.binder(true);
        event.on_top = r.boolean();
      } else if (kind == "WindowStateResizeItem" || kind == "WindowStateInsetsControlChangeItem") {
        event.kind = kind == "WindowStateResizeItem" ? ClientEventKind::WindowResize
                                                    : ClientEventKind::WindowInsets;
        if (!window_decoder) r.fail("window transaction decoder was not installed");
        window_decoder(r, event);
      } else {
        r.fail("unsupported ClientTransaction item " + kind);
      }
      event.payload_complete = true;
    }
    if (r.remaining() != 0) r.fail("trailing bytes after ClientTransaction");
    result.complete = true;
  } catch (const WireError& error) {
    result.error = error.what();
  }
  result.consumed_bytes = r.position() - start;
  return result;
}

}  // namespace

BindServicesResult decodeBindApplicationServices(const AParcel* parcel) {
  BindServicesResult result;
  if (!parcel) { result.error = "null Parcel"; return result; }
  ParcelReader r(parcel);
  const int32_t start = r.position();
  try {
    (void)r.string16();  // package/process name
    if (!r.boolean()) r.fail("null bindApplication ApplicationInfo");
    skipApplicationInfo(r);
    r.skipString16(); r.skipString16();  // SDK sandbox volume UUID/package
    if (r.boolean()) r.fail("SDK sandbox binding is outside this POC's manifest");
    if (r.boolean()) {
      // ProviderInfoList.writeToParcel writes one typed-list count. This
      // manifest has no providers; reject elements instead of guessing layouts.
      r.requireEmptyList("bindApplication providers");
    }
    r.requireNull("bindApplication instrumentation ComponentName");
    r.requireNull("bindApplication ProfilerInfo");
    r.requireNull("bindApplication instrumentation arguments");
    if (r.binder().get() || r.binder().get())
      r.fail("instrumentation Binder is outside this POC's manifest");
    r.words(1);  // debugMode
    (void)r.boolean(); (void)r.boolean();  // Binder tracking/allocation tracking
    (void)r.boolean(); (void)r.boolean();  // restricted backup/persistent
    if (!r.boolean()) r.fail("null bindApplication Configuration");
    skipConfiguration(r);
    if (!r.boolean()) r.fail("null bindApplication CompatibilityInfo");
    // CompatibilityInfo.writeToParcel, pinned in bind-sources-lock.json.
    r.words(6);  // compatibility flags, density and four scale floats
    if (r.boolean()) {
      r.words(1);  // CameraCompatibilityInfo.rotateAndCropRotation
      (void)r.boolean(); (void)r.boolean();  // sensor orientation/letterbox
      r.words(1);  // displayRotationSandbox
      (void)r.boolean();  // allowTransformInverseDisplay
    }
    const int32_t displays = r.count("override density display IDs");
    if (displays > 0) r.words(displays);

    // AIDL's Map uses Parcel.writeMap: entry count, then writeValue(key/value).
    // String and IBinder values are not length-prefixed. This is not a Bundle.
    const int32_t count = r.count("bindApplication service map", true, 128);
    constexpr int32_t kValueNull = -1, kValueString = 0, kValueBinder = 15;
    for (int32_t i = 0; i < count; ++i) {
      if (r.i32() != kValueString) r.fail("service map key is not a String");
      const std::string name = r.string16();
      if (name.empty() || name.size() > 256) r.fail("invalid service map name");
      const int32_t type = r.i32();
      ndk::SpAIBinder service;
      if (type == kValueBinder) service = r.binder();
      else if (type != kValueNull) r.fail("service map value is not an IBinder");
      if (!result.services.emplace(name, std::move(service)).second)
        r.fail("duplicate service map name");
    }
    result.prefix_complete = true;
  } catch (const WireError& error) {
    result.error = error.what();
    result.services.clear();  // Never publish a partially decoded capability map.
  }
  result.consumed_bytes = r.position() - start;
  (void)AParcel_setDataPosition(parcel, start);
  return result;
}

DecodeResult decodeClientTransaction(const AParcel* parcel, WindowItemDecoder window_decoder) {
  if (!parcel) return DecodeResult{false, "null Parcel", {}, 0, true};
  const int32_t start = AParcel_getDataPosition(parcel);
  auto modern = decodeVariant(parcel, true, window_decoder);
  (void)AParcel_setDataPosition(parcel, start);
  const bool contains_launch = std::any_of(modern.events.begin(), modern.events.end(),
      [](const ClientEvent& event) { return event.kind == ClientEventKind::Launch; });
  if (!contains_launch) return modern;
  auto legacy_flag = decodeVariant(parcel, false, window_decoder);
  (void)AParcel_setDataPosition(parcel, start);

  // Both source-defined Intent layouts are attempted as entire structured
  // parses; there is no byte scanning or unframed payload guessing.
  if (modern.complete && legacy_flag.complete && contains_launch) {
    modern.complete = false;
    modern.error = "ambiguous Android 17 Intent feature-flag layout; refusing transaction";
    return modern;
  }
  if (modern.complete) return modern;
  if (legacy_flag.complete) return legacy_flag;
  if (legacy_flag.consumed_bytes > modern.consumed_bytes) return legacy_flag;
  return modern;
}

const char* clientEventName(ClientEventKind kind) {
  switch (kind) {
    case ClientEventKind::Launch: return "launch";
    case ClientEventKind::Resume: return "resume";
    case ClientEventKind::Pause: return "pause";
    case ClientEventKind::Stop: return "stop";
    case ClientEventKind::Destroy: return "destroy";
    case ClientEventKind::TopResumed: return "top-resumed";
    case ClientEventKind::WindowResize: return "window-resize";
    case ClientEventKind::WindowInsets: return "window-insets";
    case ClientEventKind::Unknown: return "unknown";
  }
  return "unknown";
}

}  // namespace execapp
