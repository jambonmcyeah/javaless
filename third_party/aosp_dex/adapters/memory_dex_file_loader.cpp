/*
 * Copyright (C) 2017 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Selected and adapted from DexFileLoader::OpenCommon and the non-ZIP branch
// of DexFileLoader::Open at ART b753cf97923c3695338d21466fa14c57b480a59a.
// See UPSTREAM.json and README.md for the exact origin and adaptations.

#include "javaless/aosp_dex.h"

#include <bit>
#include <limits>
#include <utility>

#include "dex/dex_file_verifier.h"
#include "dex/standard_dex_file.h"

namespace art {

// StandardDexFile and DexFile grant their upstream loader access to construction
// and Init. Only the verified memory entry point is selected into this build;
// there is no ZIP, file descriptor, mapping, OAT, or compatibility loader API.
class DexFileLoader {
 public:
  static std::unique_ptr<const DexFile> OpenVerifiedMemory(
      const std::shared_ptr<DexFileContainer>& container,
      const std::uint8_t* base,
      const std::string& location,
      std::string& error) {
    const auto size = static_cast<std::size_t>(container->End() - base);
    if (size < sizeof(StandardDexFile::Header) || !StandardDexFile::IsMagicValid(base)) {
      error = "Invalid or truncated standard DEX file '" + location + "'";
      return nullptr;
    }
    const auto* header = reinterpret_cast<const DexFile::Header*>(base);
    if (!StandardDexFile::IsVersionValid(base) ||
        header->header_size_ != header->GetExpectedHeaderSize() ||
        size < header->header_size_) {
      error = "Invalid or truncated DEX version/header in '" + location + "'";
      return nullptr;
    }
    const auto actual_offset = static_cast<std::size_t>(base - container->Begin());
    if (header->GetVersion() >= DexFile::kDexContainerVersion) {
      const auto* extended = reinterpret_cast<const DexFile::HeaderV41*>(base);
      // ART's constructor forms its shared data range before DexFileVerifier
      // runs. Establish that range's physical origin using the typed header
      // before constructing the view, including for malformed container input.
      if (extended->header_offset_ != actual_offset ||
          extended->container_size_ < actual_offset + sizeof(DexFile::HeaderV41)) {
        error = "Invalid DEX container bounds in '" + location + "'";
        return nullptr;
      }
      // The entry point receives one complete image. ART permits a view into
      // a larger mapping, so its verifier alone cannot detect an ignored tail
      // or a later header that silently shortens the declared container.
      if (extended->container_size_ != container->Size()) {
        error = "DEX header does not declare the complete physical container in '" + location + "'";
        return nullptr;
      }
    } else if (actual_offset != 0 || header->file_size_ != container->Size()) {
      error = "Ordinary DEX must start at offset zero and cover the complete input image in '" +
              location + "'";
      return nullptr;
    }
    auto file = std::unique_ptr<DexFile>(new StandardDexFile(
        base, location, header->checksum_, /*oat_dex_file=*/nullptr, container));
    if (!file->Init(&error) ||
        !dex::Verify(file.get(), location.c_str(), /*verify_checksum=*/true, &error)) {
      return nullptr;
    }
    return file;
  }
};

}  // namespace art

namespace javaless::aosp_dex {
namespace {

class OwnedMemoryContainer final : public art::MemoryDexFileContainer {
 public:
  explicit OwnedMemoryContainer(std::shared_ptr<const std::vector<std::uint8_t>> bytes)
      : art::MemoryDexFileContainer(bytes->data(), bytes->size()), bytes_(std::move(bytes)) {}

 private:
  const std::shared_ptr<const std::vector<std::uint8_t>> bytes_;
};

}  // namespace

std::expected<DexFiles, std::string> open_memory(
    std::shared_ptr<const std::vector<std::uint8_t>> bytes,
    std::string_view location) {
  static_assert(std::endian::native == std::endian::little,
                "The selected ART DEX implementation expects a little-endian host");
  if (!bytes || bytes->size() < sizeof(art::DexFile::Header)) {
    return std::unexpected("DEX input is too short to contain its header");
  }
  if (bytes->size() > std::numeric_limits<std::uint32_t>::max()) {
    return std::unexpected("DEX input exceeds the format's 32-bit container size");
  }
  if (reinterpret_cast<std::uintptr_t>(bytes->data()) % alignof(art::DexFile::Header) != 0) {
    return std::unexpected("DEX input is not aligned for its header");
  }

  const auto container = std::make_shared<OwnedMemoryContainer>(std::move(bytes));
  DexFiles files;
  std::size_t header_offset = 0;
  for (std::size_t index = 0;; ++index) {
    if (header_offset > container->Size() ||
        container->Size() - header_offset < sizeof(art::DexFile::Header) ||
        header_offset % alignof(art::DexFile::Header) != 0) {
      return std::unexpected("DEX container has an invalid following header offset");
    }
    std::string unit_location(location);
    if (index != 0) {
      unit_location += "!classes" + std::to_string(index + 1) + ".dex";
    }
    std::string error;
    auto file = art::DexFileLoader::OpenVerifiedMemory(
        container, container->Begin() + header_offset, unit_location, error);
    if (!file) {
      return std::unexpected(std::move(error));
    }
    const std::size_t file_size = file->GetHeader().file_size_;
    if (file_size < sizeof(art::DexFile::Header) ||
        file_size > container->Size() - header_offset) {
      return std::unexpected("DEX container entry has an invalid file size");
    }
    const bool last = file->IsDexContainerLastEntry();
    files.push_back(std::move(file));
    header_offset += file_size;
    if (last) {
      return files;
    }
  }
}

}  // namespace javaless::aosp_dex
