#pragma once

#include <android/binder_auto_utils.h>
#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>

#include <map>
#include <string>

namespace backend::android17::os::detail {

// The transport and reference counting APIs below are public NDK APIs. Service
// discovery and process pool setup are platform exports, resolved explicitly.
class PlatformBinder {
 public:
  bool initialize(std::string* error);
  // Called once on the native main loop before finishing attachment. These
  // capabilities are supplied by system_server, as in ServiceManager's Java
  // cache; some services intentionally deny a new service_manager find.
  void setServiceCache(std::map<std::string, ::ndk::SpAIBinder> services);
  ::ndk::SpAIBinder service(const char* name, std::string* error) const;

 private:
  void* library_ = nullptr;  // Intentionally kept until process exit.
  AIBinder* (*check_service_)(const char*) = nullptr;
  std::map<std::string, ::ndk::SpAIBinder> service_cache_;
};

// RAII request/reply for a private wire method that cannot be NDK-generated.
// AIBinder_prepareTransaction writes the interface header of the associated
// AIBinder_Class. The callee must have been associated with its descriptor.
class BinderCall {
 public:
  explicit BinderCall(const ::ndk::SpAIBinder& target);
  ~BinderCall();
  BinderCall(const BinderCall&) = delete;
  BinderCall& operator=(const BinderCall&) = delete;
  AParcel* input() const { return input_; }
  const AParcel* reply() const { return output_; }
  void transact(transaction_code_t code, bool oneway = false);

 private:
  ::ndk::SpAIBinder target_;
  AParcel* input_ = nullptr;
  AParcel* output_ = nullptr;
};

void writeInt(AParcel* parcel, int32_t value);
void writeLong(AParcel* parcel, int64_t value);
void writeFloat(AParcel* parcel, float value);
void writeBinder(AParcel* parcel, const ::ndk::SpAIBinder& binder);
void writeString(AParcel* parcel, const std::string& value);
void writeAsciiString8(AParcel* parcel, const char* value);
void writeNullString(AParcel* parcel);

// A separate class is used per descriptor; remote association is essential for
// NDK prepareTransaction to emit Java's expected interface token.
bool associateRemote(const ::ndk::SpAIBinder& binder, const char* descriptor,
                     std::string* error);

}  // namespace backend::android17::os::detail

