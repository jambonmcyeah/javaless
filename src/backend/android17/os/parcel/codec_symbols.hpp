#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace backend::android17::os::detail {

inline constexpr std::string_view codec_identity_symbol = "javaless_codec_v1_identity";
inline constexpr std::size_t codec_identity_size = 72;
inline constexpr std::size_t max_codec_operations = 1024;

// This is a closed ABI allowlist, not a namespace-prefix exemption. Keep it in
// agreement with codec_abi.h; new imports require a bridge implementation and
// boundary tests. Generated modules never import a generic opcode dispatcher.
inline constexpr std::array codec_bridge_symbols{
    std::string_view{"javaless_codec_v1_reset"},
    std::string_view{"javaless_codec_v1_status"},
    std::string_view{"javaless_codec_v1_fail"},
    std::string_view{"javaless_codec_v1_location"},
    std::string_view{"javaless_codec_v1_position"},
    std::string_view{"javaless_codec_v1_seek"},
    std::string_view{"javaless_codec_v1_remaining"},
    std::string_view{"javaless_codec_v1_step"},
    std::string_view{"javaless_codec_v1_enter"},
    std::string_view{"javaless_codec_v1_leave"},
    std::string_view{"javaless_codec_v1_allocate"},
    std::string_view{"javaless_codec_v1_check_count"},
    std::string_view{"javaless_codec_v1_read_i8"},
    std::string_view{"javaless_codec_v1_write_i8"},
    std::string_view{"javaless_codec_v1_read_u16"},
    std::string_view{"javaless_codec_v1_write_u16"},
    std::string_view{"javaless_codec_v1_read_i32"},
    std::string_view{"javaless_codec_v1_write_i32"},
    std::string_view{"javaless_codec_v1_read_i64"},
    std::string_view{"javaless_codec_v1_write_i64"},
    std::string_view{"javaless_codec_v1_read_bool"},
    std::string_view{"javaless_codec_v1_write_bool"},
    std::string_view{"javaless_codec_v1_read_f32"},
    std::string_view{"javaless_codec_v1_write_f32"},
    std::string_view{"javaless_codec_v1_read_f64"},
    std::string_view{"javaless_codec_v1_write_f64"},
    std::string_view{"javaless_codec_v1_read_string"},
    std::string_view{"javaless_codec_v1_write_string"},
    std::string_view{"javaless_codec_v1_copy_string"},
    std::string_view{"javaless_codec_v1_read_string8"},
    std::string_view{"javaless_codec_v1_write_string8"},
    std::string_view{"javaless_codec_v1_read_i8_array"},
    std::string_view{"javaless_codec_v1_write_i8_array"},
    std::string_view{"javaless_codec_v1_read_i32_array"},
    std::string_view{"javaless_codec_v1_write_i32_array"},
    std::string_view{"javaless_codec_v1_read_i64_array"},
    std::string_view{"javaless_codec_v1_write_i64_array"},
    std::string_view{"javaless_codec_v1_read_f32_array"},
    std::string_view{"javaless_codec_v1_write_f32_array"},
    std::string_view{"javaless_codec_v1_read_f64_array"},
    std::string_view{"javaless_codec_v1_write_f64_array"},
    std::string_view{"javaless_codec_v1_read_string_array"},
    std::string_view{"javaless_codec_v1_write_string_array"},
    std::string_view{"javaless_codec_v1_read_binder"},
    std::string_view{"javaless_codec_v1_write_binder"},
    std::string_view{"javaless_codec_v1_read_parcel_fd"},
    std::string_view{"javaless_codec_v1_write_parcel_fd"},
    std::string_view{"javaless_codec_v1_read_status"},
    std::string_view{"javaless_codec_v1_write_status"},
};

} // namespace backend::android17::os::detail

