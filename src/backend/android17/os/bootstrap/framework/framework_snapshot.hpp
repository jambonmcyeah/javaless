#pragma once

#include "backend/android17/os/bootstrap/framework/framework_snapshot_types.hpp"
#include "backend/android17/os/bootstrap/discovery_progress.hpp"

#include <jni.h>

namespace backend::android17::os::detail {

// Owns JNI references only during the existing framework bootstrap. Construct,
// use, and destroy on that JNIEnv's thread before exec. Object IDs are opaque
// bootstrap handles, never wire data or a valid part of the post-exec handoff.
class FrameworkSnapshot {
public:
    explicit FrameworkSnapshot(JNIEnv* env, DiscoveryObserver observer = {})
        : env_(env), observer_(std::move(observer)) {}
    ~FrameworkSnapshot();
    FrameworkSnapshot(const FrameworkSnapshot&) = delete;
    FrameworkSnapshot& operator=(const FrameworkSnapshot&) = delete;

    bool Initialize(jobject context, std::string* error);
    SnapshotObjectId application_info() const { return application_info_; }
    SnapshotObjectId configuration() const { return configuration_; }

    bool DiscoverBootClasspath(BootClasspath* result, std::string* error);
    // Visits standard classes.dex/classes2.dex/... entries in numeric order.
    // Public ZipFile APIs decompress each bounded entry directly into memory.
    // The byte buffer is valid during the visitor call and is not retained.
    bool VisitDexEntries(const std::string& archive_path, const DexVisitor& visitor,
                         std::string* error, std::string_view owner = {});

    // Access only exact references requested by the parsed reader program.
    // No field enumeration, hidden-API exemptions, or runtime patching occurs.
    bool ReadField(const backend::common::os::detail::SnapshotField& field, SnapshotObjectId receiver,
                   SnapshotValue* result, std::string* error);
    // The compiler must approve this as a relevant branch flag. Only no-arg
    // static methods with primitive return values are accepted by this API.
    bool ReadStaticPrimitive(const backend::common::os::detail::SnapshotMethod& method, SnapshotValue* result,
                             std::string* error);
    // Class.getMethod resolves one exact public method, including an inherited
    // interface default. The returned owner and return type describe the
    // actual reflected method; no Java call to that method is performed.
    bool ResolveVirtualMethod(SnapshotObjectId receiver, const backend::common::os::detail::SnapshotMethod& declared,
                              backend::common::os::detail::SnapshotMethod* resolved, std::string* error);
    // Resolve a const-class through the defining method's class loader without
    // initializing the referenced class. No private ART layout is inspected.
    bool ResolveClassLiteral(const backend::common::os::detail::SnapshotMethod& context, const std::string& descriptor,
                             SnapshotMetadata* result, std::string* error);
    // Only Object.getClass and the explicit no-argument Class metadata methods
    // documented by the implementation are accepted. Arbitrary Java methods
    // and values derived from an incoming Parcel are not evaluated here.
    bool ReadClassMetadata(SnapshotObjectId receiver, const backend::common::os::detail::SnapshotMethod& method,
                           SnapshotMetadata* result, std::string* error);
    bool ObjectDescriptor(SnapshotObjectId object, std::string* result,
                          std::string* error);

    // Public constructors create independent validation probes. A copy must
    // have an exact constructor taking its runtime class; subclasses are never
    // silently sliced into a base ApplicationInfo or Configuration object.
    bool CreateDefaultObject(const std::string& descriptor, SnapshotObjectId* result,
                             std::string* error);
    bool CreateCopyObject(SnapshotObjectId source, SnapshotObjectId* result,
                          std::string* error);

    // Calls the actual object's public writeToParcel(Parcel, 0), without an
    // AIDL typed-object marker. Binder/FD-containing samples are rejected by
    // Parcel.marshall rather than copied as raw transport capabilities.
    bool Serialize(SnapshotObjectId object, SerializedSample* result,
                   std::string* error);

private:
    bool Retain(jobject object, SnapshotObjectId* result, std::string* error);
    jobject Lookup(SnapshotObjectId object) const;
    bool Describe(jobject object, std::string* result, std::string* error);

    JNIEnv* env_ = nullptr;
    DiscoveryObserver observer_;
    std::vector<jobject> objects_;
    SnapshotObjectId application_info_ = kNullSnapshotObject;
    SnapshotObjectId configuration_ = kNullSnapshotObject;
};

}  // namespace backend::android17::os::detail
