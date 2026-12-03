#include "backend/android17/os/parcel/framework_layouts.hpp"
#include "framework_layout_fixture.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
int checks = 0;
int failures = 0;

void Check(bool condition, const char* message) {
  ++checks;
  if (!condition) {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", message);
  }
}

void Put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) bytes.at(offset + i) = static_cast<uint8_t>(value >> (8 * i));
}

void DecodeFailure(const std::vector<uint8_t>& bytes, const char* message) {
  backend::android17::os::detail::FrameworkLayouts output;
  output.application_info.name = "unchanged";
  std::string error;
  Check(!backend::android17::os::detail::DecodeFrameworkLayouts(bytes, &output, &error), message);
  Check(!error.empty(), "malformed bundle has an error");
  Check(output.application_info.name == "unchanged", "failed decode publishes no partial layout");
}
}  // namespace

int main() {
  using backend::android17::os::detail::parcel_program::Instruction;
  using backend::android17::os::detail::parcel_program::Op;
  std::string error;
  auto layouts = TestFrameworkLayouts();
  Check(!backend::android17::os::detail::HasFrameworkLayouts(), "no implicit default layout installation");
  Check(backend::android17::os::detail::GetFrameworkLayouts() == nullptr, "uninstalled layout pointer is null");
  Check(backend::android17::os::detail::ValidateFrameworkLayouts(layouts, &error), "validate two named reader programs");
  std::vector<uint8_t> bytes;
  Check(backend::android17::os::detail::EncodeFrameworkLayouts(layouts, &bytes, &error), "encode bounded layout bundle");
  Check(bytes.size() > 32 && bytes.size() <= backend::android17::os::detail::kMaxFrameworkLayoutsBytes,
        "bundle contains a header and bounded program payloads");
  backend::android17::os::detail::FrameworkLayouts decoded;
  Check(backend::android17::os::detail::DecodeFrameworkLayouts(bytes, &decoded, &error), "decode complete layout bundle");
  std::vector<uint8_t> roundtrip;
  Check(backend::android17::os::detail::EncodeFrameworkLayouts(decoded, &roundtrip, &error) && bytes == roundtrip,
        "all field labels, instructions, and register operands round-trip exactly");

  for (const size_t offset : {size_t{0}, size_t{8}, size_t{12}, size_t{16}, size_t{20},
                             size_t{24}, size_t{28}, size_t{32}, size_t{40}}) {
    auto bad = bytes;
    bad[offset] ^= 0x80;
    DecodeFailure(bad, "reject corrupt bundle metadata or nested program header");
  }
  for (const size_t length : {size_t{0}, size_t{7}, size_t{31}, size_t{32}, bytes.size() - 1}) {
    DecodeFailure(std::vector<uint8_t>(bytes.begin(), bytes.begin() + length),
                  "reject truncated bundle without publishing partial programs");
  }
  auto trailing = bytes;
  trailing.push_back(0);
  DecodeFailure(trailing, "reject unclaimed trailing bytes");
  auto overflow = bytes;
  Put32(overflow, 20, UINT32_MAX);
  Put32(overflow, 24, UINT32_MAX);
  DecodeFailure(overflow, "program-boundary arithmetic cannot wrap");
  DecodeFailure(std::vector<uint8_t>(backend::android17::os::detail::kMaxFrameworkLayoutsBytes + 1, 0),
                "reject aggregate input beyond bounded maximum");
  Check(!backend::android17::os::detail::DecodeFrameworkLayouts(nullptr, bytes.size(), &decoded, &error),
        "reject null data pointer");
  Check(!backend::android17::os::detail::DecodeFrameworkLayouts(bytes, nullptr, &error), "reject null decoder output");
  Check(!backend::android17::os::detail::EncodeFrameworkLayouts(layouts, nullptr, &error), "reject null encoder output");

  auto bad = layouts;
  bad.application_info.name = "Configuration";
  Check(!backend::android17::os::detail::ValidateFrameworkLayouts(bad, &error), "reject duplicate or renamed program roles");
  bad = layouts;
  bad.application_info.instructions = {Instruction{}};
  Check(!backend::android17::os::detail::ValidateFrameworkLayouts(bad, &error), "reject empty application reader");
  bad = layouts;
  bad.configuration.instructions[1].flags = 0;
  Check(!backend::android17::os::detail::ValidateFrameworkLayouts(bad, &error), "reject missing configuration bounds capture");
  bad = layouts;
  bad.configuration.instructions.insert(bad.configuration.instructions.begin(),
                                        bad.configuration.instructions[1]);
  Check(!backend::android17::os::detail::ValidateFrameworkLayouts(bad, &error), "reject ambiguous configuration captures");
  bad = layouts;
  bad.application_info.instructions.insert(bad.application_info.instructions.begin(),
                                           bad.configuration.instructions[1]);
  Check(!backend::android17::os::detail::ValidateFrameworkLayouts(bad, &error), "application reader cannot publish window bounds");
  bad = layouts;
  bad.application_info.instructions[0].dst = bad.application_info.register_count;
  Check(!backend::android17::os::detail::ValidateFrameworkLayouts(bad, &error), "validate nested program registers");
  bad = layouts;
  bad.application_info.instructions.assign(4000, layouts.application_info.instructions[0]);
  bad.application_info.instructions.push_back(Instruction{});
  std::vector<uint8_t> unchanged{1, 2, 3};
  Check(!backend::android17::os::detail::EncodeFrameworkLayouts(bad, &unchanged, &error), "reject oversized combined program encoding");
  Check(unchanged == std::vector<uint8_t>({1, 2, 3}), "failed encode does not replace output");
  Check(!backend::android17::os::detail::InstallFrameworkLayouts(bad, &error), "oversized programs cannot bypass encoded aggregate bound");
  Check(!backend::android17::os::detail::HasFrameworkLayouts(), "failed install publishes no program");

  Check(backend::android17::os::detail::InstallFrameworkLayouts(layouts, &error), "install validated programs once");
  Check(backend::android17::os::detail::HasFrameworkLayouts(), "successful installation is visible");
  const auto* installed = backend::android17::os::detail::GetFrameworkLayouts();
  Check(installed && installed->application_info.instructions[1].field ==
                        "ApplicationInfo.syntheticName", "immutable published program owns its labels");
  layouts.application_info.instructions[1].field = "changed caller copy";
  Check(installed && installed->application_info.instructions[1].field ==
                        "ApplicationInfo.syntheticName", "caller mutation cannot change installed program");
  Check(!backend::android17::os::detail::InstallFrameworkLayouts(TestFrameworkLayouts(), &error),
        "reject a second installation before it can affect readers");
  Check(installed == backend::android17::os::detail::GetFrameworkLayouts(), "published layout address stays stable");
  std::printf("framework_layouts_test: %d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
