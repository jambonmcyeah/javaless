#pragma once

#include "backend/common/os/bootstrap/parcel/codec_dex_binding.hpp"

#include <array>

namespace backend::android17::os::detail {

// Android 17's entry shapes and primitive Parcel equivalences. These private
// framework assumptions stay in the versioned target; the common analyzer has
// no Android Parcel owner, method names, argument order, or platform identity.
struct CodecDexTarget final {
    [[nodiscard]] static constexpr common::os::detail::CodecDexTargetBinding binding() noexcept {
        return {
            .identity = "android17-parcel-v1", .platform = "android17",
            .parcel_descriptor = "Landroid/os/Parcel;",
            .reader = common::os::detail::CodecDexEntryBinding{
                "readFromParcel", "(Landroid/os/Parcel;)V", 2, 1, std::nullopt},
            .writer = common::os::detail::CodecDexEntryBinding{
                "writeToParcel", "(Landroid/os/Parcel;I)V", 3, 1, 2},
            .operations = operations_,
        };
    }

private:
    inline static constexpr std::array operations_{
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readInt", "()I", "I", common::os::detail::CodecWireEncoding::int32},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeInt", "(I)V", "I", common::os::detail::CodecWireEncoding::int32},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readLong", "()J", "J", common::os::detail::CodecWireEncoding::int64},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeLong", "(J)V", "J", common::os::detail::CodecWireEncoding::int64},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readFloat", "()F", "F", common::os::detail::CodecWireEncoding::float32},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeFloat", "(F)V", "F", common::os::detail::CodecWireEncoding::float32},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readDouble", "()D", "D", common::os::detail::CodecWireEncoding::float64},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeDouble", "(D)V", "D", common::os::detail::CodecWireEncoding::float64},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readBoolean", "()Z", "Z", common::os::detail::CodecWireEncoding::boolean},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeBoolean", "(Z)V", "Z", common::os::detail::CodecWireEncoding::boolean},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readByte", "()B", "B", common::os::detail::CodecWireEncoding::byte},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeByte", "(B)V", "B", common::os::detail::CodecWireEncoding::byte},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readString", "()Ljava/lang/String;", "Ljava/lang/String;", common::os::detail::CodecWireEncoding::string16},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeString", "(Ljava/lang/String;)V", "Ljava/lang/String;", common::os::detail::CodecWireEncoding::string16},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readString16", "()Ljava/lang/String;", "Ljava/lang/String;", common::os::detail::CodecWireEncoding::string16},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeString16", "(Ljava/lang/String;)V", "Ljava/lang/String;", common::os::detail::CodecWireEncoding::string16},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "readString8", "()Ljava/lang/String;", "Ljava/lang/String;", common::os::detail::CodecWireEncoding::string8},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeString8", "(Ljava/lang/String;)V", "Ljava/lang/String;", common::os::detail::CodecWireEncoding::string8},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "createBooleanArray", "()[Z", "[Z", common::os::detail::CodecWireEncoding::boolean_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeBooleanArray", "([Z)V", "[Z", common::os::detail::CodecWireEncoding::boolean_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "createByteArray", "()[B", "[B", common::os::detail::CodecWireEncoding::byte_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeByteArray", "([B)V", "[B", common::os::detail::CodecWireEncoding::byte_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "createCharArray", "()[C", "[C", common::os::detail::CodecWireEncoding::char_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeCharArray", "([C)V", "[C", common::os::detail::CodecWireEncoding::char_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "createIntArray", "()[I", "[I", common::os::detail::CodecWireEncoding::int32_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeIntArray", "([I)V", "[I", common::os::detail::CodecWireEncoding::int32_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "createLongArray", "()[J", "[J", common::os::detail::CodecWireEncoding::int64_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeLongArray", "([J)V", "[J", common::os::detail::CodecWireEncoding::int64_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "createFloatArray", "()[F", "[F", common::os::detail::CodecWireEncoding::float32_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeFloatArray", "([F)V", "[F", common::os::detail::CodecWireEncoding::float32_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::read_value,
            "createDoubleArray", "()[D", "[D", common::os::detail::CodecWireEncoding::float64_array},
        common::os::detail::CodecDexOperationBinding{common::os::detail::CodecOperationRole::write_value,
            "writeDoubleArray", "([D)V", "[D", common::os::detail::CodecWireEncoding::float64_array},
    };
};
static_assert(common::os::detail::CodecDexTarget<CodecDexTarget>);

} // namespace backend::android17::os::detail
