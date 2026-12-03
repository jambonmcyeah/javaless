#include "backend/android17/app/runtime/client_transaction.hpp"
#include "native_parcel_fixture.h"
#include "client_rect_codec_fixture.hpp"

#include <cstdio>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
int checks = 0;
int failures = 0;

void Check(bool condition, const char* description) {
  ++checks;
  if (!condition) {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", description);
  }
}

bool Contains(const std::string& text, const std::string& fragment) {
  return text.find(fragment) != std::string::npos;
}

struct Fixture {
  AParcel parcel;
  std::map<std::string, int32_t> fields;
  int32_t entry = 0;
  int32_t map_end = 0;

  int32_t offset(const std::string& field) const { return fields.at(field); }
  void patch(const std::string& field, int32_t value) {
    const auto position = static_cast<size_t>(offset(field));
    const auto bits = static_cast<uint32_t>(value);
    for (size_t i = 0; i < 4; ++i) parcel.bytes.at(position + i) = (bits >> (i * 8)) & 0xff;
  }
};

class Writer {
 public:
  explicit Writer(int32_t entry) {
    fixture.entry = entry;
    fixture.parcel.position = entry;
    fixture.parcel.bytes.resize(static_cast<size_t>(entry), 0xa5);
  }

  void word(const std::string& name, int32_t value) {
    mark(name);
    const auto bits = static_cast<uint32_t>(value);
    for (int i = 0; i < 4; ++i) fixture.parcel.bytes.push_back((bits >> (i * 8)) & 0xff);
  }
  void wide(const std::string& name, int64_t value) {
    const auto bits = static_cast<uint64_t>(value);
    word(name, static_cast<int32_t>(bits));
    word("", static_cast<int32_t>(bits >> 32));
  }
  void string8(const std::string& name, const char* value) { string(name, value, false); }
  void string16(const std::string& name, const char* value) { string(name, value, true); }
  void strings8(const std::string& name, std::initializer_list<const char*> values) {
    word(name, static_cast<int32_t>(values.size()));
    for (const char* value : values) string8("", value);
  }
  void binder(const std::string& name, AIBinder* value) {
    mark(name);
    fixture.parcel.binder_objects.emplace(position(), value);
    fixture.parcel.bytes.resize(fixture.parcel.bytes.size() + 24, 0);
  }
  int32_t position() const { return static_cast<int32_t>(fixture.parcel.bytes.size()); }
  Fixture fixture;

 private:
  void mark(const std::string& name) {
    if (!name.empty() && !fixture.fields.emplace(name, position()).second) {
      throw std::runtime_error("duplicate fixture field " + name);
    }
  }
  void string(const std::string& name, const char* value, bool utf16) {
    if (!value) { word(name, -1); return; }
    const std::string text(value);
    word(name, static_cast<int32_t>(text.size()));
    for (const unsigned char ch : text) {
      fixture.parcel.bytes.push_back(ch);
      if (utf16) fixture.parcel.bytes.push_back(0);
    }
    fixture.parcel.bytes.push_back(0);
    if (utf16) fixture.parcel.bytes.push_back(0);
    while (fixture.parcel.bytes.size() % 4) fixture.parcel.bytes.push_back(0);
  }
};

// These are synthetic fixtures derived from the pinned Java writers, not phone
// captures. Each serialized field is written explicitly so changes can be
// checked against protocol/source/{PackageItemInfo,ApplicationInfo}.java instead
// of duplicating the native decoder's groups of skipped words.
void WriteApplicationInfo(Writer& w, bool metadata) {
  w.word("app.squash", 0);  // Parcel.maybeWriteSquashed: first occurrence.
  w.string8("app.name", nullptr);
  w.string8("app.packageName", "dev.execapp");
  w.word("app.labelRes", 0);
  w.word("app.labelKind", 1);  // TextUtils: plain CharSequence.
  w.string8("app.label", "Native test");
  w.word("app.icon", 0);
  w.word("app.logo", 0);
  if (metadata) {
    // BaseBundle: length excludes the magic and trailing mHasIntent.
    w.word("app.metadataLength", 20);
    w.word("app.metadataMagic", 0x4c444e42);
    w.word("", 1);  // ArrayMap entry count.
    w.string16("", "a");
    w.word("", 1);  // Parcel.VAL_INTEGER.
    w.word("", 7);
    w.word("app.metadataHasIntent", 0);
  } else {
    w.word("app.metadataLength", -1);
  }
  w.word("app.banner", 0);
  w.word("app.showUserIcon", -10000);
  w.word("app.archived", 0);
  w.string8("app.taskAffinity", "dev.execapp");
  w.string8("app.permission", nullptr);
  w.string8("app.processName", "dev.execapp");
  w.string8("app.className", nullptr);
  w.word("app.theme", 0x01030224);
  w.word("app.flags", 0);
  w.word("app.privateFlags", 0);
  w.word("app.privateFlagsExt", 0);
  w.word("app.requiresSmallestWidthDp", 0);
  w.word("app.compatibleWidthLimitDp", 0);
  w.word("app.largestWidthLimitDp", 0);
  w.word("app.storageUuidPresent", 1);
  w.wide("app.storageUuidMost", 0x123456789);
  w.wide("app.storageUuidLeast", 0xabcdef);
  w.string8("app.scanSourceDir", "/data/app/test");
  w.string8("app.scanPublicSourceDir", "/data/app/test");
  w.string8("app.sourceDir", "/data/app/test/base.apk");
  w.string8("app.publicSourceDir", "/data/app/test/base.apk");
  w.word("app.splitNames", -1);
  w.word("app.splitSourceDirs", -1);
  w.word("app.splitPublicSourceDirs", -1);
  w.word("app.splitDependencies", -1);
  w.string8("app.nativeLibraryDir", "/data/app/test/lib/arm64");
  w.string8("app.secondaryNativeLibraryDir", nullptr);
  w.string8("app.nativeLibraryRootDir", "/data/app/test/lib");
  w.word("app.nativeLibraryRootRequiresIsa", 1);
  w.string8("app.primaryCpuAbi", "arm64-v8a");
  w.string8("app.secondaryCpuAbi", nullptr);
  w.strings8("app.resourceDirs", {"/vendor/overlay/example.apk"});
  w.strings8("app.overlayPaths", {});
  w.string8("app.seInfo", "default:targetSdkVersion=37");
  w.string8("app.seInfoUser", ":complete");
  w.word("app.sharedLibraryFiles", -1);
  w.word("app.sharedLibraryInfos", 0);
  w.word("app.optionalSharedLibraryInfos", -1);
  w.string8("app.dataDir", "/data/user/0/dev.execapp");
  w.string8("app.deviceProtectedDataDir", "/data/user_de/0/dev.execapp");
  w.string8("app.credentialProtectedDataDir", "/data/user/0/dev.execapp");
  w.word("app.uid", 10456);
  w.word("app.pccUid", -1);
  w.word("app.minSdkVersion", 37);
  w.word("app.targetSdkVersion", 37);
  w.wide("app.longVersionCode", 2);
  w.word("app.enabled", 1);
  w.word("app.enabledSetting", 0);
  w.word("app.installLocation", 0);
  w.string8("app.manageSpaceActivityName", nullptr);
  w.string8("app.backupAgentName", nullptr);
  w.word("app.backupAgentProcess", 0);
  w.word("app.descriptionRes", 0);
  w.word("app.uiOptions", 0);
  w.word("app.fullBackupContent", 0);
  w.word("app.dataExtractionRulesRes", 0);
  w.word("app.crossProfile", 0);
  w.word("app.networkSecurityConfigRes", 0);
  w.word("app.category", -1);
  w.word("app.targetSandboxVersion", 1);
  w.string8("app.classLoaderName", nullptr);
  w.word("app.splitClassLoaderNames", -1);
  w.word("app.compileSdkVersion", 37);
  w.string8("app.compileSdkVersionCodename", "REL");
  w.string8("app.appComponentFactory", nullptr);
  w.word("app.iconRes", 0);
  w.word("app.roundIconRes", 0);
  w.word("app.hiddenApiPolicy", -1);
  w.word("app.hiddenUntilInstalled", 0);
  w.string8("app.zygotePreloadName", nullptr);
  w.string8("app.zygotePreloadNativeLib", nullptr);
  w.string8("app.zygotePreloadNativeFunc", nullptr);
  w.word("app.gwpAsanMode", -1);
  w.word("app.memtagMode", -1);
  w.word("app.nativeHeapZeroInitialized", -1);
  w.word("app.requestRawExternalStorageAccess", -1);
  w.wide("app.createTimestamp", 123456);
  w.word("app.processClassCount", 1);
  w.string16("app.processClassKey", "dev.execapp");
  w.string16("app.processClassValue", "android.app.Application");
  w.word("app.localeConfigRes", 0);
  w.word("app.allowCrossUidActivitySwitch", 0);
  w.word("app.pageSizeFlags", 0);
  w.word("app.isAppLockSupported", 0);
  w.word("app.isAppLockEnabled", 0);
  w.word("app.unalignedNativeLibraries", -1);
  w.word("app.knownCertCount", 1);
  w.string16("app.knownCert", "synthetic-certificate");
}

// Configuration.writeToParcel, WindowConfiguration.writeToParcel, LocaleList.
void WriteConfiguration(Writer& w) {
  w.word("config.fontScale", 0x3f800000);
  w.word("config.mcc", 0);
  w.word("config.mnc", 0);
  w.word("config.localesPresent", 1);
  w.string8("config.locales", "en-US");
  for (const char* name : {"userSetLocale", "touchscreen", "keyboard", "keyboardHidden",
                          "hardKeyboardHidden", "navigation", "navigationHidden", "orientation",
                          "screenLayout", "colorMode", "uiMode", "screenWidthDp", "screenHeightDp",
                          "smallestScreenWidthDp", "densityDpi", "compatScreenWidthDp",
                          "compatScreenHeightDp", "compatSmallestScreenWidthDp"}) {
    w.word(std::string("config.") + name, 0);
  }
  for (const char* name : {"boundsLeft", "boundsTop", "boundsRight", "boundsBottom"})
    w.word(std::string("config.") + name, 0);
  w.word("config.appBoundsPresent", 0);
  for (const char* name : {"maxLeft", "maxTop", "maxRight", "maxBottom", "windowingMode",
                          "activityType", "alwaysOnTop", "rotation", "displayRotation",
                          "assetsSeq", "seq", "fontWeightAdjustment", "grammaticalGender"}) {
    w.word(std::string("config.") + name, 0);
  }
}

struct Service { const char* name; AIBinder* binder; };

void WriteSyntheticConfiguration(Writer& w) {
  w.word("config.syntheticNumber", 37);
  w.word("config.boundsLeft", 11);
  w.word("config.boundsTop", 22);
  w.word("config.boundsRight", 111);
  w.word("config.boundsBottom", 222);
  w.word("config.syntheticEnabled", 1);
}

Fixture MakeBindFixture(int32_t entry, bool metadata, std::initializer_list<Service> services,
                        bool synthetic_layout = false) {
  Writer w(entry);
  w.string16("bind.processName", "dev.execapp");
  w.word("bind.infoPresent", 1);
  if (synthetic_layout) {
    w.word("app.squash", 0);
    w.word("app.syntheticNumber", 37);
    w.string8("app.syntheticName", "fixture-only");
    w.word("app.syntheticEnabled", 1);
  } else {
    WriteApplicationInfo(w, metadata);
  }
  w.string16("bind.sdkSandboxVolume", nullptr);
  w.string16("bind.sdkSandboxPackage", nullptr);
  w.word("bind.isSdkSandbox", 0);
  w.word("bind.providersPresent", 1);
  w.word("bind.providersCount", 0);  // ProviderInfoList.writeTypedList.
  w.word("bind.instrumentationComponent", 0);
  w.word("bind.profilerInfo", 0);
  w.word("bind.testArguments", 0);
  w.binder("bind.instrumentationWatcher", nullptr);
  w.binder("bind.uiAutomation", nullptr);
  w.word("bind.debugMode", 0);
  w.word("bind.enableBinderTracking", 0);
  w.word("bind.trackAllocation", 0);
  w.word("bind.restrictedBackup", 0);
  w.word("bind.persistent", 0);
  w.word("bind.configPresent", 1);
  if (synthetic_layout) WriteSyntheticConfiguration(w);
  else WriteConfiguration(w);
  w.word("bind.compatPresent", 1);
  w.word("compat.flags", 0);
  w.word("compat.density", 420);
  w.word("compat.scale", 0x3f800000);
  w.word("compat.invertedScale", 0x3f800000);
  w.word("compat.densityScale", 0x3f800000);
  w.word("compat.invertedDensityScale", 0x3f800000);
  w.word("compat.cameraPresent", 1);
  w.word("compat.cameraRotation", 0);
  w.word("compat.cameraForceSensor", 0);
  w.word("compat.cameraLetterbox", 0);
  w.word("compat.cameraDisplayRotation", 0);
  w.word("compat.cameraInverseDisplay", 0);
  w.word("compat.overrideDensityCount", 2);
  w.word("compat.overrideDisplay0", 0);
  w.word("compat.overrideDisplay1", 1);
  w.word("services.count", static_cast<int32_t>(services.size()));
  int index = 0;
  for (const auto& service : services) {
    const std::string prefix = "services." + std::to_string(index++);
    w.word(prefix + ".keyType", 0);  // Parcel.VAL_STRING.
    w.string16(prefix + ".key", service.name);
    w.word(prefix + ".valueType", service.binder ? 15 : -1);  // VAL_IBINDER / VAL_NULL.
    if (service.binder) w.binder(prefix + ".binder", service.binder);
  }
  w.fixture.map_end = w.position();
  // The production contract intentionally stops at the service map; later
  // bindApplication arguments are not decoded or claimed to be validated.
  w.word("unusedSuffix", static_cast<int32_t>(0xfeedfaceU));
  return std::move(w.fixture);
}

void CheckFailure(Fixture& fixture, AIBinder& binder, const char* description) {
  const auto result = backend::android17::app::detail::decodeBindApplicationServices(&fixture.parcel);
  Check(!result.prefix_complete, description);
  Check(!result.error.empty(), "failure has a diagnostic");
  Check(result.services.empty(), "failed bind publishes no partial service map");
  Check(fixture.parcel.position == fixture.entry, "failed bind restores caller cursor");
  Check(binder.references == 1, "failed bind releases all acquired Binder references");
}

void TestAdaptiveReaders(AIBinder& window) {
  std::string error;
  Check(backend::android17::os::detail::InstallNativeParcelLayouts(TestNativeParcelLayouts(), &error),
        "install synthetic programs after all pinned-reader tests");
  auto fixture = MakeBindFixture(20, false, {{"window", &window}, {"optional", nullptr}}, true);
  {
    const auto result = backend::android17::app::detail::decodeBindApplicationServices(&fixture.parcel);
    if (!result.prefix_complete) std::fprintf(stderr, "adaptive fixture: %s\n", result.error.c_str());
    Check(result.prefix_complete && result.error.empty(), "installed programs decode a different field layout");
    Check(result.services.size() == 2 && result.services.count("window") == 1 &&
              result.services.at("window").get() == &window,
          "adaptive field consumption finds exact downstream service capabilities");
    Check(result.consumed_bytes == fixture.map_end - fixture.entry,
          "adaptive bind stops at the same service-map contract boundary");
    Check(fixture.parcel.position == fixture.entry, "adaptive success restores incoming cursor");
    Check(window.references == 2, "adaptive successful map owns its Binder reference");
  }
  Check(window.references == 1, "adaptive result releases its owned Binder");
  auto bad_length = MakeBindFixture(20, false, {{"window", &window}}, true);
  bad_length.patch("app.syntheticName", INT32_MAX);
  const auto failed = backend::android17::app::detail::decodeBindApplicationServices(&bad_length.parcel);
  Check(!failed.prefix_complete && failed.services.empty(), "adaptive invalid length publishes no services");
  Check(Contains(failed.error, "ApplicationInfo.syntheticName") &&
            Contains(failed.error, "invalid string length 2147483647") &&
            Contains(failed.error, "field_start=" + std::to_string(bad_length.offset("app.syntheticName"))),
        "discovered field names and rejected length remain in native diagnostics");
  Check(Contains(failed.error, "parcel_start=20") && Contains(failed.error, "0x7fffffff"),
        "adaptive failure retains bounded Parcel-context diagnostics");
  Check(bad_length.parcel.position == bad_length.entry, "adaptive failure restores incoming cursor");
  auto unseen = MakeBindFixture(20, false, {{"window", &window}}, true);
  unseen.patch("app.squash", 4);
  CheckFailure(unseen, window, "adaptive reader preserves outer squash-reference validation");
  auto bad_map = MakeBindFixture(20, false, {{"window", &window}, {"other", nullptr}}, true);
  bad_map.patch("services.1.valueType", 1);
  CheckFailure(bad_map, window, "adaptive downstream failure releases previously decoded capabilities");
  auto bad_config = MakeBindFixture(20, false, {{"window", &window}}, true);
  bad_config.patch("config.syntheticEnabled", 2);
  CheckFailure(bad_config, window, "adaptive Configuration failure rejects the whole bind prefix");

  Writer valid_config(8);
  WriteSyntheticConfiguration(valid_config);
  backend::android17::os::detail::ParcelReader config_reader(&valid_config.fixture.parcel);
  backend::android17::os::detail::WireRect bounds;
  backend::android17::app::detail::skipConfiguration(config_reader, &bounds);
  Check(bounds.left == 11 && bounds.top == 22 && bounds.right == 111 && bounds.bottom == 222,
        "Configuration native reader publishes typed window bounds after full success");
  Check(config_reader.position() == valid_config.position(), "Configuration native reader consumes its exact body");
  Writer failed_config(8);
  WriteSyntheticConfiguration(failed_config);
  failed_config.fixture.patch("config.syntheticEnabled", 2);
  backend::android17::os::detail::ParcelReader failed_reader(&failed_config.fixture.parcel);
  bounds = {1, 2, 3, 4};
  bool threw = false;
  try {
    backend::android17::app::detail::skipConfiguration(failed_reader, &bounds);
  } catch (const backend::android17::os::detail::WireError&) {
    threw = true;
  }
  Check(threw, "Configuration rejects a malformed tail after consuming its bounds");
  Check(bounds.left == 1 && bounds.top == 2 && bounds.right == 3 && bounds.bottom == 4,
        "failed Configuration never publishes partially decoded bounds");
}

Fixture MakeStartFixture(AIBinder* token, bool followed_by_stop = false) {
  Writer writer(12);
  writer.word("transaction.present", 1);
  writer.word("transaction.count", followed_by_stop ? 2 : 1);
  writer.string16("start.class", "android.app.servertransaction.StartActivityItem");
  writer.binder("start.token", token);
  writer.word("start.sceneTransitionInfo", 0);
  if (followed_by_stop) {
    writer.string16("stop.class", "android.app.servertransaction.StopActivityItem");
    writer.binder("stop.token", token);
  }
  return std::move(writer.fixture);
}

void TestStartTransaction() {
  AIBinder activity{19, 1};
  for (const bool followed_by_stop : {false, true}) {
    auto fixture = MakeStartFixture(&activity, followed_by_stop);
    {
      const auto result = backend::android17::app::detail::decodeClientTransaction(&fixture.parcel);
      Check(result.complete && result.error.empty(), "pinned StartActivityItem layout is decoded");
      Check(result.events.size() == (followed_by_stop ? 2u : 1u), "start consumes exactly its own payload");
      if (!result.events.empty()) {
        Check(result.events[0].kind == backend::android17::app::detail::ClientEventKind::Start &&
                  result.events[0].token.get() == &activity && result.events[0].payload_complete,
              "start publishes a complete event with its actual activity token");
      }
      if (followed_by_stop && result.events.size() == 2) {
        Check(result.events[1].kind == backend::android17::app::detail::ClientEventKind::Stop,
              "start preserves the boundary of the following stop item");
      }
      Check(result.consumed_bytes == static_cast<int32_t>(fixture.parcel.bytes.size()) - fixture.entry,
            "start transaction consumes all and only its argument bytes");
      Check(fixture.parcel.position == fixture.entry, "successful start decoding restores caller position");
    }
    Check(activity.references == 1, "start result releases its Binder references");
  }
  auto check_failure = [&](Fixture& fixture, const char* diagnostic, const char* description) {
    {
      const auto result = backend::android17::app::detail::decodeClientTransaction(&fixture.parcel);
      Check(!result.complete && Contains(result.error, diagnostic), description);
      Check(fixture.parcel.position == fixture.entry, "failed start decoding restores caller position");
    }
    Check(activity.references == 1, "failed start result does not leak Binder references");
  };
  auto nonnull_scene = MakeStartFixture(&activity);
  nonnull_scene.patch("start.sceneTransitionInfo", 1);
  check_failure(nonnull_scene, "StartActivityItem.sceneTransitionInfo",
                "unsupported scene-transition data is rejected without guessing its length");
  auto truncated = MakeStartFixture(&activity);
  truncated.parcel.bytes.resize(static_cast<size_t>(truncated.offset("start.sceneTransitionInfo") + 3));
  check_failure(truncated, "StartActivityItem.sceneTransitionInfo",
                "truncated StartActivityItem presence word is rejected with its field context");
  auto trailing = MakeStartFixture(&activity);
  trailing.parcel.bytes.insert(trailing.parcel.bytes.end(), 4, 0);
  check_failure(trailing, "trailing bytes", "unexpected vendor tail after start is rejected");
  auto null_token = MakeStartFixture(nullptr);
  check_failure(null_token, "required Binder is null", "StartActivityItem must carry a real activity token");
}
}  // namespace

int main(int argc, char** argv) noexcept {
  if (argc != 2) {
    std::fprintf(stderr, "usage: client_transaction_test VERIFIED_RECT_ARTIFACT\n");
    return 2;
  }
  const auto installed = tests::install_client_rect_codec_fixture(argv[1]);
  if (!installed) {
    std::fprintf(stderr, "generated Rect fixture: %s\n", installed.error().message.c_str());
    return 1;
  }
  using backend::android17::app::detail::decodeBindApplicationServices;
  AIBinder window{7, 1};
  for (const bool metadata : {false, true}) {
    auto fixture = MakeBindFixture(16, metadata, {{"window", &window}, {"optional", nullptr}});
    {
      const auto result = decodeBindApplicationServices(&fixture.parcel);
      if (!result.prefix_complete) std::fprintf(stderr, "valid fixture: %s\n", result.error.c_str());
      Check(result.prefix_complete, "source-derived bind prefix succeeds");
      Check(result.error.empty(), "successful bind has no error");
      Check(result.services.size() == 2, "all service-map entries retained");
      const auto service = result.services.find("window");
      Check(service != result.services.end() && service->second.get() == &window,
            "service capability retains the actual decoded Binder");
      const auto optional = result.services.find("optional");
      Check(optional != result.services.end() && !optional->second.get(), "null service is preserved");
      Check(window.references == 2, "successful bind owns a strong reference");
      Check(result.consumed_bytes == fixture.map_end - fixture.entry,
            "only the documented prefix is consumed");
      Check(fixture.parcel.position == fixture.entry, "successful bind restores caller cursor");
    }
    Check(window.references == 1, "successful result releases its Binder on destruction");
  }

  // Reproduce the reported error mechanics, not the phone's unknown wire data:
  // one invalid signed length at absolute byte 272, observed cursor byte 276.
  const auto template_fixture = MakeBindFixture(0, false, {{"window", &window}});
  const int32_t padding = 272 - template_fixture.offset("app.scanSourceDir");
  Check(padding >= 0 && padding % 4 == 0, "synthetic prefix can align the target length at 272");
  auto bad_length = MakeBindFixture(padding, false, {{"window", &window}});
  bad_length.patch("app.scanSourceDir", 0x7fffffff);
  const auto error = decodeBindApplicationServices(&bad_length.parcel);
  Check(!error.prefix_complete, "oversized string length rejected");
  Check(Contains(error.error, "invalid string length 2147483647"), "invalid raw length is reported");
  Check(Contains(error.error, "length_offset=272"), "diagnostic identifies length-word offset");
  Check(Contains(error.error, "at Parcel byte 276"), "diagnostic preserves cursor-after-length semantics");
  Check(Contains(error.error, "ApplicationInfo.scanSourceDir"), "diagnostic names the failed field");
  Check(Contains(error.error, "field_start=272"), "diagnostic records the field start");
  Check(Contains(error.error, "0x7fffffff"), "bounded raw-word diagnostic includes the invalid length");
  Check(Contains(error.error, "parcel_start=" + std::to_string(padding)), "diagnostic records entry offset");
  Check(bad_length.parcel.position == padding, "raw-word inspection does not move caller cursor");
  Check(error.services.empty(), "invalid length exposes no services");

  auto negative_length = MakeBindFixture(8, false, {{"window", &window}});
  negative_length.patch("app.processName", -2);
  CheckFailure(negative_length, window, "negative non-null string length rejected");
  auto bad_boolean = MakeBindFixture(8, false, {{"window", &window}});
  bad_boolean.patch("app.nativeLibraryRootRequiresIsa", 2);
  CheckFailure(bad_boolean, window, "invalid Boolean rejected");
  auto unseen_squash = MakeBindFixture(8, false, {{"window", &window}});
  unseen_squash.patch("app.squash", 4);
  CheckFailure(unseen_squash, window, "unseen squash reference rejected");
  auto unsupported_list = MakeBindFixture(8, false, {{"window", &window}});
  unsupported_list.patch("app.sharedLibraryInfos", 1);
  CheckFailure(unsupported_list, window, "unsupported nonempty structured list rejected");
  auto bad_bundle = MakeBindFixture(8, true, {{"window", &window}});
  bad_bundle.patch("app.metadataMagic", 0);
  CheckFailure(bad_bundle, window, "invalid metadata Bundle magic rejected");

  for (const auto& cut : std::vector<std::pair<const char*, int32_t>>{
           {"app.storageUuidMost", 7}, {"app.scanSourceDir", 2}, {"app.scanSourceDir", 5},
           {"config.fontScale", 3}, {"config.boundsBottom", 3}, {"services.1.valueType", 2}, {"services.1.binder", 23}}) {
    auto truncated = MakeBindFixture(12, true, {{"window", &window}, {"other", &window}});
    truncated.parcel.bytes.resize(static_cast<size_t>(truncated.offset(cut.first) + cut.second));
    CheckFailure(truncated, window, "truncated prefix rejected without partial services");
  }

  auto bad_key = MakeBindFixture(12, false, {{"window", &window}, {"other", nullptr}});
  bad_key.patch("services.1.keyType", 1);
  CheckFailure(bad_key, window, "invalid second map key rejects previously decoded capabilities");
  auto bad_value = MakeBindFixture(12, false, {{"window", &window}, {"other", nullptr}});
  bad_value.patch("services.1.valueType", 1);
  CheckFailure(bad_value, window, "non-Binder map value rejects previously decoded capabilities");
  auto duplicate = MakeBindFixture(12, false, {{"window", &window}, {"window", &window}});
  CheckFailure(duplicate, window, "duplicate map key releases both decoded Binder references");
  const auto null_parcel = decodeBindApplicationServices(nullptr);
  Check(!null_parcel.prefix_complete && null_parcel.services.empty(), "null Parcel rejected safely");
  TestAdaptiveReaders(window);
  TestStartTransaction();
  Check(tests::client_rect_codec_calls() > 0,
        "protocol fixtures execute the actual generated Rect ELF over the separate host Parcel transport");
  std::printf("client_transaction_test: %d checks, %d failures (synthetic source-derived fixtures)\n",
              checks, failures);
  return failures ? 1 : 0;
}
