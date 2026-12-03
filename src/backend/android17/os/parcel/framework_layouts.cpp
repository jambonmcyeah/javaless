#include "backend/android17/os/parcel/framework_layouts.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>

namespace backend::android17::os::detail {
namespace {

constexpr std::array<uint8_t, 8> kMagic = {'A', '1', '7', 'L', 'A', 'Y', 'T', 0};
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderSize = 32;
std::mutex g_install_mutex;
std::unique_ptr<const FrameworkLayouts> g_installed;
std::atomic<const FrameworkLayouts*> g_published{nullptr};

bool Fail(std::string* error, const std::string& message) {
  if (error) *error = message;
  return false;
}

void Put32(std::vector<uint8_t>& bytes, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) bytes.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

uint32_t Get32(const uint8_t* bytes) {
  uint32_t value = 0;
  for (unsigned i = 0; i < 4; ++i) value |= uint32_t{bytes[i]} << (8 * i);
  return value;
}

bool HasRead(const parcel_program::Program& program) {
  for (const auto& instruction : program.instructions) {
    if (instruction.op >= parcel_program::Op::ReadI32 &&
        instruction.op <= parcel_program::Op::ReadRect) return true;
  }
  return false;
}

}  // namespace

bool ValidateFrameworkLayouts(const FrameworkLayouts& layouts, std::string* error) {
  if (layouts.application_info.name != kApplicationInfoLayoutName ||
      layouts.configuration.name != kConfigurationLayoutName)
    return Fail(error, "framework layouts must contain ApplicationInfo and Configuration programs");
  for (const auto* program : {&layouts.application_info, &layouts.configuration}) {
    std::string reason;
    if (!parcel_program::ValidateProgram(*program, &reason))
      return Fail(error, program->name + ": " + reason);
    if (!HasRead(*program)) return Fail(error, program->name + " program contains no wire reads");
  }
  size_t captures = 0;
  for (const auto& instruction : layouts.application_info.instructions) {
    if (instruction.op == parcel_program::Op::ReadRect &&
        (instruction.flags & parcel_program::kCaptureRect))
      return Fail(error, "ApplicationInfo program must not publish window bounds");
  }
  for (const auto& instruction : layouts.configuration.instructions) {
    if (instruction.op == parcel_program::Op::ReadRect &&
        (instruction.flags & parcel_program::kCaptureRect)) ++captures;
  }
  if (captures != 1) return Fail(error, "Configuration program must declare exactly one bounds capture");
  if (error) error->clear();
  return true;
}

bool EncodeFrameworkLayouts(const FrameworkLayouts& layouts, std::vector<uint8_t>* bytes,
                            std::string* error) {
  if (!bytes) return Fail(error, "null framework layout output");
  if (!ValidateFrameworkLayouts(layouts, error)) return false;
  std::vector<uint8_t> application, configuration;
  if (!parcel_program::EncodeProgram(layouts.application_info, &application, error) ||
      !parcel_program::EncodeProgram(layouts.configuration, &configuration, error)) return false;
  const size_t total = kHeaderSize + application.size() + configuration.size();
  if (total > kMaxFrameworkLayoutsBytes) return Fail(error, "framework layout bundle exceeds its limit");
  std::vector<uint8_t> encoded;
  encoded.reserve(total);
  encoded.insert(encoded.end(), kMagic.begin(), kMagic.end());
  Put32(encoded, kVersion);
  Put32(encoded, static_cast<uint32_t>(total));
  Put32(encoded, 2);  // Exactly the two explicitly named schema programs.
  Put32(encoded, static_cast<uint32_t>(application.size()));
  Put32(encoded, static_cast<uint32_t>(configuration.size()));
  Put32(encoded, 0);
  encoded.insert(encoded.end(), application.begin(), application.end());
  encoded.insert(encoded.end(), configuration.begin(), configuration.end());
  *bytes = std::move(encoded);
  return true;
}

bool DecodeFrameworkLayouts(const uint8_t* bytes, size_t size, FrameworkLayouts* layouts,
                            std::string* error) {
  if (!layouts) return Fail(error, "null decoded framework layouts");
  if (!bytes || size < kHeaderSize || size > kMaxFrameworkLayoutsBytes)
    return Fail(error, "invalid framework layout bundle size");
  if (!std::equal(kMagic.begin(), kMagic.end(), bytes)) return Fail(error, "framework layout magic mismatch");
  if (Get32(bytes + 8) != kVersion) return Fail(error, "unsupported framework layout version");
  if (Get32(bytes + 12) != size) return Fail(error, "framework layout total size mismatch");
  if (Get32(bytes + 16) != 2) return Fail(error, "framework layout bundle must contain exactly two programs");
  const uint32_t application_size = Get32(bytes + 20);
  const uint32_t configuration_size = Get32(bytes + 24);
  if (Get32(bytes + 28) != 0) return Fail(error, "nonzero framework layout reserved field");
  if (application_size == 0 || configuration_size == 0 ||
      uint64_t{kHeaderSize} + application_size + configuration_size != size)
    return Fail(error, "invalid framework layout program boundaries");
  FrameworkLayouts decoded;
  if (!parcel_program::DecodeProgram(bytes + kHeaderSize, application_size,
                                     &decoded.application_info, error) ||
      !parcel_program::DecodeProgram(bytes + kHeaderSize + application_size, configuration_size,
                                     &decoded.configuration, error)) return false;
  if (!ValidateFrameworkLayouts(decoded, error)) return false;
  *layouts = std::move(decoded);
  return true;
}

bool InstallFrameworkLayouts(FrameworkLayouts layouts, std::string* error) {
  if (!ValidateFrameworkLayouts(layouts, error)) return false;
  // Enforce the same aggregate bound even for callers that did not deserialize.
  std::vector<uint8_t> encoded;
  if (!EncodeFrameworkLayouts(layouts, &encoded, error)) return false;
  std::lock_guard<std::mutex> lock(g_install_mutex);
  if (g_installed) return Fail(error, "framework layouts are already installed");
  g_installed = std::make_unique<const FrameworkLayouts>(std::move(layouts));
  g_published.store(g_installed.get(), std::memory_order_release);
  return true;
}

const FrameworkLayouts* GetFrameworkLayouts() {
  return g_published.load(std::memory_order_acquire);
}

bool HasFrameworkLayouts() { return GetFrameworkLayouts() != nullptr; }

}  // namespace backend::android17::os::detail
