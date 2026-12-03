#include "backend/android17/os/runtime/platform_binder.hpp"

#include "backend/android17/os/parcel/parcel_reader.hpp"

#include <dlfcn.h>

#include <map>
#include <mutex>
#include <cstring>
#include <utility>

namespace backend::android17::os::detail {
namespace {

void checked(binder_status_t status, const char* operation) {
  if (status != STATUS_OK) {
    throw WireError(std::string(operation) + ": Binder status=" + std::to_string(status));
  }
}
void* remoteCreate(void* data) { return data; }
void remoteDestroy(void*) {}
binder_status_t remoteTransact(AIBinder*, transaction_code_t, const AParcel*, AParcel*) {
  return STATUS_UNKNOWN_TRANSACTION;
}

}  // namespace

bool PlatformBinder::initialize(std::string* error) {
  library_ = dlopen("libbinder_ndk.so", RTLD_NOW | RTLD_LOCAL);
  if (!library_) { *error = std::string("dlopen libbinder_ndk: ") + dlerror(); return false; }
  check_service_ = reinterpret_cast<decltype(check_service_)>(
      dlsym(library_, "AServiceManager_checkService"));
  auto set_max = reinterpret_cast<bool (*)(uint32_t)>(
      dlsym(library_, "ABinderProcess_setThreadPoolMaxThreadCount"));
  auto start_pool = reinterpret_cast<void (*)()>(
      dlsym(library_, "ABinderProcess_startThreadPool"));
  if (!check_service_ || !set_max || !start_pool) {
    *error = "platform libbinder_ndk exports unavailable: service lookup/thread pool";
    return false;
  }
  if (!set_max(4)) { *error = "could not configure native Binder thread pool"; return false; }
  start_pool();
  return true;
}

void PlatformBinder::setServiceCache(std::map<std::string, ::ndk::SpAIBinder> services) {
  service_cache_ = std::move(services);
}

::ndk::SpAIBinder PlatformBinder::service(const char* name, std::string* error) const {
  const auto cached = service_cache_.find(name);
  if (cached != service_cache_.end() && cached->second.get()) return cached->second;
  ::ndk::SpAIBinder result(check_service_ ? check_service_(name) : nullptr);
  if (!result.get()) *error = std::string("service unavailable or denied: ") + name;
  return result;
}

BinderCall::BinderCall(const ::ndk::SpAIBinder& target) : target_(target) {
  if (!target_.get()) throw WireError("null target Binder");
  checked(AIBinder_prepareTransaction(target_.get(), &input_), "prepareTransaction");
}

BinderCall::~BinderCall() {
  if (input_) AParcel_delete(input_);
  if (output_) AParcel_delete(output_);
}

void BinderCall::transact(transaction_code_t code, bool oneway) {
  checked(AIBinder_transact(target_.get(), code, &input_, &output_, oneway ? FLAG_ONEWAY : 0),
          "transact");
  if (!oneway) {
    AStatus* raw = nullptr;
    checked(AParcel_readStatusHeader(output_, &raw), "readStatusHeader");
    ::ndk::ScopedAStatus status(raw);
    if (!status.isOk()) throw WireError("remote exception: " + status.getDescription());
  }
}

void writeInt(AParcel* parcel, int32_t value) { checked(AParcel_writeInt32(parcel, value), "writeInt"); }
void writeLong(AParcel* parcel, int64_t value) { checked(AParcel_writeInt64(parcel, value), "writeLong"); }
void writeFloat(AParcel* parcel, float value) { checked(AParcel_writeFloat(parcel, value), "writeFloat"); }
void writeBinder(AParcel* parcel, const ::ndk::SpAIBinder& binder) {
  checked(AParcel_writeStrongBinder(parcel, binder.get()), "writeBinder");
}
void writeString(AParcel* parcel, const std::string& value) {
  checked(AParcel_writeString(parcel, value.c_str(), static_cast<int32_t>(value.size())), "writeString");
}
void writeNullString(AParcel* parcel) { checked(AParcel_writeString(parcel, nullptr, -1), "writeNullString"); }
void writeAsciiString8(AParcel* parcel, const char* value) {
  // Java Parcel.writeString8: byte count excluding NUL, then NUL-terminated
  // bytes padded to four. This helper deliberately supports ASCII literals only.
  if (!value) { writeInt(parcel, -1); return; }
  const size_t length = std::strlen(value);
  if (length > 4096) throw WireError("String8 literal too long");
  for (size_t i = 0; i < length; ++i)
    if (static_cast<unsigned char>(value[i]) > 127) throw WireError("non-ASCII String8 literal");
  writeInt(parcel, static_cast<int32_t>(length));
  for (size_t i = 0; i <= length; i += 4) {
    uint32_t word = 0;
    for (size_t j = 0; j < 4 && i + j < length; ++j)
      word |= static_cast<uint32_t>(static_cast<unsigned char>(value[i + j])) << (j * 8);
    writeInt(parcel, static_cast<int32_t>(word));
  }
}

bool associateRemote(const ::ndk::SpAIBinder& binder, const char* descriptor, std::string* error) {
  static std::mutex mutex;
  static std::map<std::string, const AIBinder_Class*> classes;
  std::lock_guard lock(mutex);
  auto found = classes.find(descriptor);
  if (found == classes.end()) {
    // AIBinder_Class retains the descriptor pointer, so keep a separately owned
    // copy for the class lifetime (which is the lifetime of this process).
    const auto inserted = classes.emplace(descriptor, nullptr);
    found = inserted.first;
    found->second = AIBinder_Class_define(found->first.c_str(), remoteCreate,
                                        remoteDestroy, remoteTransact);
  }
  if (!binder.get() || !AIBinder_associateClass(binder.get(), found->second)) {
    *error = std::string("Binder descriptor/class association failed: ") + descriptor;
    return false;
  }
  return true;
}

}  // namespace backend::android17::os::detail
