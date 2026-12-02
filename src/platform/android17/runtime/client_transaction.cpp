#include "runtime/client_transaction.h"

#include "common/native_parcel_reader.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace execapp {
namespace {

class NdkProgramReader final : public parcel_wire::Reader {
 public:
  explicit NdkProgramReader(ParcelReader& reader) : reader_(reader) {}
  int32_t position() const override { return reader_.position(); }
  int32_t size() const override { return reader_.size(); }
  int32_t i32() override { return reader_.i32(); }
  int64_t i64() override { return reader_.i64(); }
  void skipBytes(int64_t bytes) override { reader_.skipBytes(bytes); }
  void field(const std::string& name) override { reader_.field(name); }
  [[noreturn]] void fail(const std::string& message) const override { reader_.fail(message); }
  void captureRect(const parcel_wire::Rect& value) override {
    if (captured_) reader_.fail("Configuration program captured bounds more than once");
    bounds_ = {value.left, value.top, value.right, value.bottom};
    captured_ = true;
  }
  bool captured() const { return captured_; }
  const WireRect& bounds() const { return bounds_; }

 private:
  ParcelReader& reader_;
  WireRect bounds_;
  bool captured_ = false;
};

void runFrameworkProgram(ParcelReader& reader, const MappedNativeParcelProgram& program,
                         bool require_bounds = false, WireRect* output_bounds = nullptr) {
  NdkProgramReader adapter(reader);
  const auto result = RunNativeParcel(program, adapter);
  if (!result.complete) throw WireError(result.error);
  if (require_bounds && !adapter.captured())
    reader.fail("Configuration program did not capture window bounds");
  // Publish typed output only after the entire discovered reader succeeds.
  if (output_bounds && adapter.captured()) *output_bounds = adapter.bounds();
  reader.clearField();
}

}  // namespace

void skipConfiguration(ParcelReader& r, WireRect* window_bounds) {
  if (const auto* layouts = GetNativeParcelLayouts()) {
    runFrameworkProgram(r, layouts->configuration, true, window_bounds);
    return;
  }
  // Configuration.writeToParcel + WindowConfiguration.writeToParcel, Android 17 r1.
  for (const char* field : {"Configuration.fontScale", "Configuration.mcc",
                           "Configuration.mnc"}) r.field(field).words(1);
  if (r.field("Configuration.locales.presence").boolean())
    r.field("Configuration.locales.languageTags").skipString8();
  for (const char* field : {
           "Configuration.userSetLocale", "Configuration.touchscreen",
           "Configuration.keyboard", "Configuration.keyboardHidden",
           "Configuration.hardKeyboardHidden", "Configuration.navigation",
           "Configuration.navigationHidden", "Configuration.orientation",
           "Configuration.screenLayout", "Configuration.colorMode", "Configuration.uiMode",
           "Configuration.screenWidthDp", "Configuration.screenHeightDp",
           "Configuration.smallestScreenWidthDp", "Configuration.densityDpi",
           "Configuration.compatScreenWidthDp", "Configuration.compatScreenHeightDp",
           "Configuration.compatSmallestScreenWidthDp"}) r.field(field).words(1);
  const WireRect bounds = r.field("WindowConfiguration.bounds").rect();
  if (window_bounds) *window_bounds = bounds;
  if (r.field("WindowConfiguration.appBounds.presence").boolean())
    (void)r.field("WindowConfiguration.appBounds").rect();
  (void)r.field("WindowConfiguration.maxBounds").rect();
  for (const char* field : {
           "WindowConfiguration.windowingMode", "WindowConfiguration.activityType",
           "WindowConfiguration.alwaysOnTop", "WindowConfiguration.rotation",
           "WindowConfiguration.displayRotation", "Configuration.assetsSeq",
           "Configuration.seq", "Configuration.fontWeightAdjustment",
           "Configuration.grammaticalGender"}) r.field(field).words(1);
  r.clearField();
}

void skipActivityWindowInfo(ParcelReader& r, WireRect* task_bounds) {
  (void)r.boolean();  // embedded
  const WireRect bounds = r.rect();
  if (task_bounds) *task_bounds = bounds;
  (void)r.rect();  // taskFragmentBounds
}

namespace {

struct RestoreParcelPosition {
  const AParcel* parcel;
  int32_t position;
  ~RestoreParcelPosition() { (void)AParcel_setDataPosition(parcel, position); }
};

void skipPlainCharSequence(ParcelReader& r, const char* field = nullptr) {
  // TextUtils.writeToParcel, *without* an AIDL typed-object presence wrapper.
  if (field) r.field(std::string(field) + ".kind");
  if (r.i32() != 1) r.fail("Spanned CharSequence is outside this POC's wire subset");
  if (field) r.field(std::string(field) + ".text");
  r.skipString8();
}

void skipPackageItemInfo(ParcelReader& r) {
  r.field("PackageItemInfo.name").skipString8();
  r.field("PackageItemInfo.packageName").skipString8();
  r.field("PackageItemInfo.labelRes").words(1);
  skipPlainCharSequence(r, "PackageItemInfo.nonLocalizedLabel");
  r.field("PackageItemInfo.icon").words(1);
  r.field("PackageItemInfo.logo").words(1);
  r.field("PackageItemInfo.metaData").skipBundle();
  r.field("PackageItemInfo.banner").words(1);
  r.field("PackageItemInfo.showUserIcon").words(1);
  (void)r.field("PackageItemInfo.isArchived").boolean();
}

void skipApplicationInfo(ParcelReader& r) {
  // ApplicationInfo is squashable. A nonzero offset must reference an actual,
  // previously decoded ApplicationInfo body in this same Parcel.
  const int32_t relative = r.field("ApplicationInfo.squashedReference").i32();
  const int32_t body_position = r.position();
  if (relative != 0) {
    if (relative < 0 || relative > body_position || (relative & 3) != 0 ||
        !r.parsed_application_info_positions.count(body_position - relative)) {
      r.fail("invalid/unseen squashed ApplicationInfo reference");
    }
    r.clearField();
    return;
  }
  if (const auto* layouts = GetNativeParcelLayouts()) {
    runFrameworkProgram(r, layouts->application_info);
    r.parsed_application_info_positions.insert(body_position);
    return;
  }
  skipPackageItemInfo(r);
  for (const char* field : {"ApplicationInfo.taskAffinity", "ApplicationInfo.permission",
                           "ApplicationInfo.processName", "ApplicationInfo.className"})
    r.field(field).skipString8();
  for (const char* field : {
           "ApplicationInfo.theme", "ApplicationInfo.flags", "ApplicationInfo.privateFlags",
           "ApplicationInfo.privateFlagsExt", "ApplicationInfo.requiresSmallestWidthDp",
           "ApplicationInfo.compatibleWidthLimitDp", "ApplicationInfo.largestWidthLimitDp"})
    r.field(field).words(1);
  if (r.field("ApplicationInfo.storageUuid.presence").boolean()) {
    (void)r.field("ApplicationInfo.storageUuid.mostSignificantBits").i64();
    (void)r.field("ApplicationInfo.storageUuid.leastSignificantBits").i64();
  }
  for (const char* field : {
           "ApplicationInfo.scanSourceDir", "ApplicationInfo.scanPublicSourceDir",
           "ApplicationInfo.sourceDir", "ApplicationInfo.publicSourceDir"})
    r.field(field).skipString8();
  r.field("ApplicationInfo.splitNames").stringArray8();
  r.field("ApplicationInfo.splitSourceDirs").stringArray8();
  r.field("ApplicationInfo.splitPublicSourceDirs").stringArray8();
  r.field("ApplicationInfo.splitDependencies").requireEmptyList("ApplicationInfo.splitDependencies");
  for (const char* field : {
           "ApplicationInfo.nativeLibraryDir", "ApplicationInfo.secondaryNativeLibraryDir",
           "ApplicationInfo.nativeLibraryRootDir"}) r.field(field).skipString8();
  (void)r.field("ApplicationInfo.nativeLibraryRootRequiresIsa").boolean();
  r.field("ApplicationInfo.primaryCpuAbi").skipString8();
  r.field("ApplicationInfo.secondaryCpuAbi").skipString8();
  r.field("ApplicationInfo.resourceDirs").stringArray8();
  r.field("ApplicationInfo.overlayPaths").stringArray8();
  r.field("ApplicationInfo.seInfo").skipString8();
  r.field("ApplicationInfo.seInfoUser").skipString8();
  r.field("ApplicationInfo.sharedLibraryFiles").stringArray8();
  r.field("ApplicationInfo.sharedLibraryInfos").requireEmptyList("ApplicationInfo.sharedLibraryInfos");
  r.field("ApplicationInfo.optionalSharedLibraryInfos")
      .requireEmptyList("ApplicationInfo.optionalSharedLibraryInfos");
  for (const char* field : {
           "ApplicationInfo.dataDir", "ApplicationInfo.deviceProtectedDataDir",
           "ApplicationInfo.credentialProtectedDataDir"}) r.field(field).skipString8();
  for (const char* field : {
           "ApplicationInfo.uid", "ApplicationInfo.pccUid", "ApplicationInfo.minSdkVersion",
           "ApplicationInfo.targetSdkVersion"}) r.field(field).words(1);
  (void)r.field("ApplicationInfo.longVersionCode").i64();
  for (const char* field : {"ApplicationInfo.enabled", "ApplicationInfo.enabledSetting",
                           "ApplicationInfo.installLocation"}) r.field(field).words(1);
  r.field("ApplicationInfo.manageSpaceActivityName").skipString8();
  r.field("ApplicationInfo.backupAgentName").skipString8();
  for (const char* field : {
           "ApplicationInfo.backupAgentProcess", "ApplicationInfo.descriptionRes",
           "ApplicationInfo.uiOptions", "ApplicationInfo.fullBackupContent",
           "ApplicationInfo.dataExtractionRulesRes"}) r.field(field).words(1);
  (void)r.field("ApplicationInfo.crossProfile").boolean();
  for (const char* field : {"ApplicationInfo.networkSecurityConfigRes", "ApplicationInfo.category",
                           "ApplicationInfo.targetSandboxVersion"}) r.field(field).words(1);
  r.field("ApplicationInfo.classLoaderName").skipString8();
  r.field("ApplicationInfo.splitClassLoaderNames").stringArray8();
  r.field("ApplicationInfo.compileSdkVersion").words(1);
  r.field("ApplicationInfo.compileSdkVersionCodename").skipString8();
  r.field("ApplicationInfo.appComponentFactory").skipString8();
  for (const char* field : {
           "ApplicationInfo.iconRes", "ApplicationInfo.roundIconRes",
           "ApplicationInfo.hiddenApiPolicy", "ApplicationInfo.hiddenUntilInstalled"})
    r.field(field).words(1);
  for (const char* field : {
           "ApplicationInfo.zygotePreloadName", "ApplicationInfo.zygotePreloadNativeLib",
           "ApplicationInfo.zygotePreloadNativeFunc"}) r.field(field).skipString8();
  for (const char* field : {"ApplicationInfo.gwpAsanMode", "ApplicationInfo.memtagMode",
                           "ApplicationInfo.nativeHeapZeroInitialized"}) r.field(field).words(1);
  const int32_t raw_storage_access =
      r.field("ApplicationInfo.requestRawExternalStorageAccess").i32();
  if (raw_storage_access < -1 || raw_storage_access > 1) r.fail("invalid nullable Boolean");
  (void)r.field("ApplicationInfo.createTimestamp").i64();
  const int32_t process_classes =
      r.field("ApplicationInfo.appClassNamesByProcess.count").count("process-class map", false);
  for (int32_t i = 0; i < process_classes; ++i) {
    const std::string entry = "ApplicationInfo.appClassNamesByProcess[" + std::to_string(i) + "]";
    r.field(entry + ".processName").skipString16();
    r.field(entry + ".className").skipString16();
  }
  for (const char* field : {
           "ApplicationInfo.localeConfigRes", "ApplicationInfo.allowCrossUidActivitySwitchFromBelow",
           "ApplicationInfo.pageSizeAppCompatFlags"}) r.field(field).words(1);
  (void)r.field("ApplicationInfo.isAppLockSupported").boolean();
  (void)r.field("ApplicationInfo.isAppLockEnabled").boolean();
  r.field("ApplicationInfo.unalignedNativeLibraries")
      .requireEmptyList("ApplicationInfo.unalignedNativeLibraries");
  r.field("ApplicationInfo.knownActivityEmbeddingCerts").stringArray16();
  r.parsed_application_info_positions.insert(body_position);
  r.clearField();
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
      } else if (kind == "StartActivityItem") {
        event.kind = ClientEventKind::Start;
        event.token = r.field("StartActivityItem.activityToken").binder(true);
        r.field("StartActivityItem.sceneTransitionInfo").requireNull("StartActivityItem.sceneTransitionInfo");
        r.clearField();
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
  const RestoreParcelPosition restore{parcel, start};
  try {
    (void)r.field("bindApplication.packageName").string16();
    if (!r.field("bindApplication.info.presence").boolean())
      r.fail("null bindApplication ApplicationInfo");
    skipApplicationInfo(r);
    r.field("bindApplication.sdkSandboxClientAppVolumeUuid").skipString16();
    r.field("bindApplication.sdkSandboxClientAppPackage").skipString16();
    if (r.field("bindApplication.isSdkInSandbox").boolean())
      r.fail("SDK sandbox binding is outside this POC's manifest");
    if (r.field("bindApplication.providerList.presence").boolean()) {
      // ProviderInfoList.writeToParcel writes one typed-list count. This
      // manifest has no providers; reject elements instead of guessing layouts.
      r.field("bindApplication.providerList.count").requireEmptyList("bindApplication providers");
    }
    r.field("bindApplication.testName.presence")
        .requireNull("bindApplication instrumentation ComponentName");
    r.field("bindApplication.profilerInfo.presence").requireNull("bindApplication ProfilerInfo");
    r.field("bindApplication.testArguments.presence")
        .requireNull("bindApplication instrumentation arguments");
    if (r.field("bindApplication.testWatcher").binder().get() ||
        r.field("bindApplication.uiAutomationConnection").binder().get())
      r.fail("instrumentation Binder is outside this POC's manifest");
    r.field("bindApplication.debugMode").words(1);
    (void)r.field("bindApplication.enableBinderTracking").boolean();
    (void)r.field("bindApplication.trackAllocation").boolean();
    (void)r.field("bindApplication.restrictedBackupMode").boolean();
    (void)r.field("bindApplication.persistent").boolean();
    if (!r.field("bindApplication.config.presence").boolean())
      r.fail("null bindApplication Configuration");
    skipConfiguration(r);
    if (!r.field("bindApplication.compatInfo.presence").boolean())
      r.fail("null bindApplication CompatibilityInfo");
    // CompatibilityInfo.writeToParcel, pinned in bind-sources-lock.json.
    for (const char* field : {
             "CompatibilityInfo.compatibilityFlags", "CompatibilityInfo.applicationDensity",
             "CompatibilityInfo.applicationScale", "CompatibilityInfo.applicationInvertedScale",
             "CompatibilityInfo.applicationDensityScale",
             "CompatibilityInfo.applicationDensityInvertedScale"}) r.field(field).words(1);
    if (r.field("CompatibilityInfo.cameraCompatibilityInfo.presence").boolean()) {
      r.field("CameraCompatibilityInfo.rotateAndCropRotation").words(1);
      (void)r.field("CameraCompatibilityInfo.shouldOverrideSensorOrientation").boolean();
      (void)r.field("CameraCompatibilityInfo.shouldLetterboxForCameraCompat").boolean();
      r.field("CameraCompatibilityInfo.displayRotationSandbox").words(1);
      (void)r.field("CameraCompatibilityInfo.shouldAllowTransformInverseDisplay").boolean();
    }
    const int32_t displays = r.field("CompatibilityInfo.overrideDensityDisplayIds.count")
        .count("override density display IDs");
    if (displays > 0) r.field("CompatibilityInfo.overrideDensityDisplayIds").words(displays);

    // AIDL's Map uses Parcel.writeMap: entry count, then writeValue(key/value).
    // String and IBinder values are not length-prefixed. This is not a Bundle.
    const int32_t count =
        r.field("bindApplication.services.count").count("bindApplication service map", true, 128);
    constexpr int32_t kValueNull = -1, kValueString = 0, kValueBinder = 15;
    for (int32_t i = 0; i < count; ++i) {
      const std::string entry = "bindApplication.services[" + std::to_string(i) + "]";
      if (r.field(entry + ".key.type").i32() != kValueString)
        r.fail("service map key is not a String");
      const std::string name = r.field(entry + ".key").string16();
      if (name.empty() || name.size() > 256) r.fail("invalid service map name");
      const int32_t type = r.field(entry + ".value.type").i32();
      ndk::SpAIBinder service;
      if (type == kValueBinder) service = r.field(entry + ".value").binder();
      else if (type != kValueNull) r.fail("service map value is not an IBinder");
      if (!result.services.emplace(name, std::move(service)).second)
        r.fail("duplicate service map name");
    }
    result.prefix_complete = true;
  } catch (const WireError& error) {
    result.services.clear();  // Never publish a partially decoded capability map.
    result.error = std::string(error.what()) + r.diagnosticWindow(start);
  }
  result.consumed_bytes = r.position() - start;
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
    case ClientEventKind::Start: return "start";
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
