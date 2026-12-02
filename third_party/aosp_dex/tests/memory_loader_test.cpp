#include "javaless/aosp_dex.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "dex/dex_instruction-inl.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

// Empty but valid DEX fixtures constructed with the upstream format types.
std::shared_ptr<Bytes> empty_dex(unsigned version, unsigned count = 1) {
  using Header = art::DexFile::Header;
  using HeaderV41 = art::DexFile::HeaderV41;
  const std::size_t header_size = version >= 41 ? sizeof(HeaderV41) : sizeof(Header);
  const std::size_t map_size = sizeof(std::uint32_t) + 2 * sizeof(art::dex::MapItem);
  const std::size_t file_size = header_size + map_size;
  auto bytes = std::make_shared<Bytes>(file_size * count);
  for (unsigned index = 0; index < count; ++index) {
    const std::size_t offset = index * file_size;
    HeaderV41 header;
    header.magic_ = {'d', 'e', 'x', '\n', '0',
                     static_cast<std::uint8_t>('0' + version / 10),
                     static_cast<std::uint8_t>('0' + version % 10), 0};
    header.file_size_ = static_cast<std::uint32_t>(file_size);
    header.header_size_ = static_cast<std::uint32_t>(header_size);
    header.endian_tag_ = art::DexFile::kDexEndianConstant;
    header.map_off_ = static_cast<std::uint32_t>(offset + header_size);
    if (version >= 41) {
      header.container_size_ = static_cast<std::uint32_t>(bytes->size());
      header.header_offset_ = static_cast<std::uint32_t>(offset);
    } else {
      header.data_off_ = static_cast<std::uint32_t>(header_size);
      header.data_size_ = static_cast<std::uint32_t>(map_size);
    }
    std::memcpy(bytes->data() + offset, &header, header_size);
    const std::uint32_t map_count = 2;
    std::memcpy(bytes->data() + offset + header_size, &map_count, sizeof(map_count));
    const std::array<art::dex::MapItem, 2> items = {{
        {art::DexFile::kDexTypeHeaderItem, 0, 1, static_cast<std::uint32_t>(offset)},
        {art::DexFile::kDexTypeMapList, 0, 1, static_cast<std::uint32_t>(offset + header_size)},
    }};
    std::memcpy(bytes->data() + offset + header_size + sizeof(map_count),
                items.data(), sizeof(items));
    auto* stored = reinterpret_cast<Header*>(bytes->data() + offset);
    stored->checksum_ = art::DexFile::CalculateChecksum(bytes->data() + offset, file_size);
  }
  return bytes;
}

bool require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << message << '\n';
  }
  return condition;
}

void refresh_checksum(Bytes& bytes, std::size_t offset = 0) {
  auto* header = reinterpret_cast<art::DexFile::Header*>(bytes.data() + offset);
  header->checksum_ = art::DexFile::CalculateChecksum(bytes.data() + offset, header->file_size_);
}

bool reject_incomplete_image(std::shared_ptr<const Bytes> bytes, const std::string& name,
                             const std::string& expected) {
  auto result = javaless::aosp_dex::open_memory(std::move(bytes), name);
  return require(!result && result.error().find(expected) != std::string::npos,
                 name + " did not fail its exact image framing check");
}

}  // namespace

int main() {
  bool ok = true;
  for (const unsigned version : {35u, 37u, 38u, 39u, 40u, 41u}) {
    auto result = javaless::aosp_dex::open_memory(empty_dex(version), "empty.dex");
    ok &= require(result.has_value(), result ? "" : result.error());
    if (result) {
      ok &= require(result->size() == 1 && result->front()->GetDexVersion() == version &&
                        result->front()->NumClassDefs() == 0,
                    "valid empty DEX metadata differs");
    }
  }

  auto bytes = empty_dex(41, 2);
  std::weak_ptr<const Bytes> lifetime = bytes;
  auto multiple = javaless::aosp_dex::open_memory(bytes, "container.dex");
  bytes.reset();
  ok &= require(multiple && multiple->size() == 2, multiple ? "041 entry count" : multiple.error());
  ok &= require(!lifetime.expired(), "returned DEX files did not retain their byte owner");
  if (multiple && multiple->size() == 2) {
    ok &= require(!multiple->front()->IsDexContainerLastEntry() &&
                      multiple->back()->IsDexContainerLastEntry(),
                  "041 entry boundary metadata differs");
    ok &= require(multiple->back()->GetLocation() == "container.dex!classes2.dex",
                  "041 second entry location differs");
  }
  multiple = std::unexpected("released");
  ok &= require(lifetime.expired(), "byte owner outlived every returned DEX file");

  // Keep each declared checksum valid: these inputs must fail framing, not
  // merely the checksum of a changed header. The old open-memory loop accepted
  // them and returned success without examining every supplied byte/unit.
  for (const unsigned version : {35u, 41u}) {
    auto trailing = empty_dex(version);
    trailing->resize(trailing->size() + 4, 0xff);
    refresh_checksum(*trailing);
    ok &= reject_incomplete_image(trailing, "trailing-" + std::to_string(version) + ".dex",
                                  version == 41 ? "complete physical container" : "complete input image");
  }

  auto shortened_first = empty_dex(41, 2);
  auto* first_header = reinterpret_cast<art::DexFile::HeaderV41*>(shortened_first->data());
  first_header->container_size_ = first_header->file_size_;
  refresh_checksum(*shortened_first);
  ok &= reject_incomplete_image(shortened_first, "shortened-first-container.dex",
                                "complete physical container");

  auto shortened_later = empty_dex(41, 3);
  const auto entry_size = reinterpret_cast<const art::DexFile::Header*>(
      shortened_later->data())->file_size_;
  auto* later_header = reinterpret_cast<art::DexFile::HeaderV41*>(
      shortened_later->data() + entry_size);
  later_header->container_size_ = entry_size * 2;
  refresh_checksum(*shortened_later, entry_size);
  ok &= reject_incomplete_image(shortened_later, "shortened-following-container.dex",
                                "complete physical container");

  auto mixed = empty_dex(41);
  const auto ordinary = empty_dex(35);
  mixed->insert(mixed->end(), ordinary->begin(), ordinary->end());
  auto* mixed_header = reinterpret_cast<art::DexFile::HeaderV41*>(mixed->data());
  mixed_header->container_size_ = static_cast<std::uint32_t>(mixed->size());
  refresh_checksum(*mixed);
  ok &= reject_incomplete_image(mixed, "legacy-following-container-header.dex", "offset zero");

  auto bad_checksum = empty_dex(35);
  bad_checksum->back() ^= 1;
  auto rejected = javaless::aosp_dex::open_memory(bad_checksum, "bad-checksum.dex");
  ok &= require(!rejected && rejected.error().find("checksum") != std::string::npos,
                "a bad checksum was not rejected by ART");

  auto bad_map = empty_dex(35);
  auto* map_header = reinterpret_cast<art::DexFile::Header*>(bad_map->data());
  map_header->map_off_ = std::numeric_limits<std::uint32_t>::max();
  map_header->checksum_ = art::DexFile::CalculateChecksum(bad_map->data(), bad_map->size());
  ok &= require(!javaless::aosp_dex::open_memory(bad_map, "bad-map.dex"),
                "an out-of-range DEX map was accepted");

  auto bad_container = empty_dex(41, 2);
  const auto first_size = reinterpret_cast<const art::DexFile::Header*>(
      bad_container->data())->file_size_;
  auto* second = reinterpret_cast<art::DexFile::HeaderV41*>(bad_container->data() + first_size);
  second->header_offset_ = std::numeric_limits<std::uint32_t>::max();
  ok &= require(!javaless::aosp_dex::open_memory(bad_container, "bad-container.dex"),
                "an invalid second DEX container origin was accepted");

  ok &= require(!javaless::aosp_dex::open_memory(nullptr, "null.dex"), "null input accepted");
  ok &= require(!javaless::aosp_dex::open_memory(std::make_shared<Bytes>(7), "short.dex"),
                "truncated input accepted");

  const std::array<std::uint16_t, 2> bytecode = {0x0313, 0xfffe};  // const/16 v3, #-2
  const auto* instruction = art::Instruction::At(bytecode.data());
  ok &= require(instruction->Opcode() == art::Instruction::CONST_16 &&
                    instruction->SizeInCodeUnits() == 2 && instruction->VRegA_21s() == 3 &&
                    instruction->VRegB_21s() == -2 &&
                    instruction->DumpString(nullptr).find("const/16") != std::string::npos,
                "upstream typed decode or disassembly differs");
  if (ok) {
    std::cout << "AOSP memory loader: versions, ownership, complete image framing, containers, rejection, decode passed\n";
  }
  return ok ? 0 : 1;
}
