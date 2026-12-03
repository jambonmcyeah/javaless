#pragma once

#include "backend/android17/os/parcel/parcel_program.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace backend::android17::os::detail {

inline constexpr const char* kApplicationInfoLayoutName = "ApplicationInfo";
inline constexpr const char* kConfigurationLayoutName = "Configuration";
inline constexpr size_t kMaxFrameworkLayoutsBytes = 128 * 1024;

// ApplicationInfo is the constructor body, including PackageItemInfo but not
// Parcel.readSquashed's outer relative-offset word. Configuration is the full
// body, including WindowConfiguration and one required typed bounds capture.
struct FrameworkLayouts {
  parcel_program::Program application_info;
  parcel_program::Program configuration;
};

bool ValidateFrameworkLayouts(const FrameworkLayouts& layouts, std::string* error);
bool EncodeFrameworkLayouts(const FrameworkLayouts& layouts, std::vector<uint8_t>* bytes,
                            std::string* error);
bool DecodeFrameworkLayouts(const uint8_t* bytes, size_t size, FrameworkLayouts* layouts,
                            std::string* error);
inline bool DecodeFrameworkLayouts(const std::vector<uint8_t>& bytes, FrameworkLayouts* layouts,
                                   std::string* error) {
  return DecodeFrameworkLayouts(bytes.data(), bytes.size(), layouts, error);
}

// Install exactly once before Binder workers start. Returned storage is
// immutable and remains valid for the process lifetime. A second install is
// rejected; no incoming transaction can switch the active reader programs.
bool InstallFrameworkLayouts(FrameworkLayouts layouts, std::string* error);
bool HasFrameworkLayouts();
const FrameworkLayouts* GetFrameworkLayouts();

}  // namespace backend::android17::os::detail
