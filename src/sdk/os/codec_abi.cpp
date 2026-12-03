#include <sdk/os/codec_abi.hpp>

#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using Component = typename backend::DefaultBackend::Codec;
using Frontend = sdk::os::Codec<>;
constexpr auto maximum_size = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
} // namespace

struct codec_call {
    core::owned<Frontend::Call> context;
    codec_status status = CODEC_OK;
    std::optional<Component::Error> error;
};

struct codec_binder {
    Component::Binder view;
};

namespace {

[[nodiscard]] codec_status status_code(Component::Status status) noexcept {
    if (status == Component::Status::ok()) return CODEC_OK;
    if (status == Component::Status::invalid_argument()) return CODEC_INVALID_ARGUMENT;
    if (status == Component::Status::parcel_error()) return CODEC_PARCEL_ERROR;
    if (status == Component::Status::limit_exceeded()) return CODEC_LIMIT_EXCEEDED;
    if (status == Component::Status::invalid_value()) return CODEC_INVALID_VALUE;
    if (status == Component::Status::unsupported()) return CODEC_UNSUPPORTED;
    if (status == Component::Status::invalid_abi()) return CODEC_INVALID_ABI;
    if (status == Component::Status::remote_exception()) return CODEC_REMOTE_EXCEPTION;
    if (status == Component::Status::resource_exhausted()) return CODEC_RESOURCE_EXHAUSTED;
    return CODEC_INVALID_ABI;
}

[[nodiscard]] Component::Status typed_status(codec_status status) noexcept {
    switch (status) {
    case CODEC_OK: return Component::Status::ok();
    case CODEC_INVALID_ARGUMENT: return Component::Status::invalid_argument();
    case CODEC_PARCEL_ERROR: return Component::Status::parcel_error();
    case CODEC_LIMIT_EXCEEDED: return Component::Status::limit_exceeded();
    case CODEC_INVALID_VALUE: return Component::Status::invalid_value();
    case CODEC_UNSUPPORTED: return Component::Status::unsupported();
    case CODEC_INVALID_ABI: return Component::Status::invalid_abi();
    case CODEC_REMOTE_EXCEPTION: return Component::Status::remote_exception();
    case CODEC_RESOURCE_EXHAUSTED: return Component::Status::resource_exhausted();
    default: return Component::Status::invalid_abi();
    }
}

[[nodiscard]] codec_status record(codec_call* call, const Component::Error& error) noexcept {
    if (!call) return CODEC_INVALID_ARGUMENT;
    if (call->status != CODEC_OK) return call->status;
    call->status = status_code(error.code);
    if (call->status == CODEC_OK) call->status = CODEC_INVALID_ABI;
    call->error = error;
    return call->status;
}

[[nodiscard]] codec_status record(codec_call* call, std::expected<void, Component::Error> result) noexcept {
    return result ? CODEC_OK : record(call, result.error());
}

[[nodiscard]] codec_status ready(codec_call* call) noexcept {
    if (!call) return CODEC_INVALID_ARGUMENT;
    if (call->status != CODEC_OK) return call->status;
    return record(call, call->context.get().result("codec operation"));
}

[[nodiscard]] codec_status invalid(codec_call* call) noexcept {
    return codec_v1_fail(call, CODEC_INVALID_ARGUMENT, 0);
}

[[nodiscard]] codec_status validate_view(codec_call* call, const void* data, std::int32_t size) noexcept {
    if (size < -1 || (size > 0 && !data) || (size == -1 && data)) return invalid(call);
    return CODEC_OK;
}

[[nodiscard]] std::optional<std::string_view> text_view(const codec_string& value) noexcept {
    if (value.size < 0) return std::nullopt;
    return std::string_view{value.data ? value.data : "", static_cast<std::size_t>(value.size)};
}

[[nodiscard]] codec_status store_text(codec_call* call,
        std::expected<std::optional<std::string_view>, Component::Error> result, codec_string* output) noexcept {
    if (!result) return record(call, result.error());
    if (!*result) { *output = {nullptr, -1}; return CODEC_OK; }
    if ((*result)->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    *output = {(*result)->data(), static_cast<std::int32_t>((*result)->size())};
    return CODEC_OK;
}

void copy_details(Component::Error& destination, const Component::Error& source) noexcept {
    destination.code = source.code;
    destination.source_location = source.source_location;
    destination.position = source.position;
    destination.parcel_error = source.parcel_error;
    destination.exception_code = source.exception_code;
    destination.service_specific_error = source.service_specific_error;
    destination.native_status = source.native_status;
}

} // namespace

extern "C" {

codec_status codec_v1_reset(codec_call* call) noexcept {
    if (!call) return CODEC_INVALID_ARGUMENT;
    auto result = call->context.get().reset();
    if (!result) return record(call, result.error());
    call->status = CODEC_OK;
    call->error.reset();
    return CODEC_OK;
}
codec_status codec_v1_status(const codec_call* call) noexcept {
    if (!call) return CODEC_INVALID_ARGUMENT;
    if (call->status != CODEC_OK) return call->status;
    const auto result = call->context.get().result("codec status");
    return result ? CODEC_OK : status_code(result.error().code);
}
codec_status codec_v1_fail(codec_call* call, codec_status status, std::uint32_t location) noexcept {
    if (const auto previous = ready(call); previous != CODEC_OK) return previous;
    if (status == CODEC_OK) status = CODEC_INVALID_ARGUMENT;
    const auto code = typed_status(status);
    const auto detail = status_code(code) == status ? 0 : status;
    auto failure = call->context.get().fail(code, location, detail);
    // Unknown ABI status is preserved at this C boundary. C++ receives the
    // selected invalid-ABI factory and the raw value in native_status.
    call->status = status;
    if (!failure) call->error = std::move(failure.error());
    else call->error = Component::Error{Component::Status::invalid_abi(), "backend accepted failure"};
    return status;
}
void codec_v1_location(codec_call* call, std::uint32_t value) noexcept {
    if (ready(call) == CODEC_OK) call->context.get().location(value);
}
codec_status codec_v1_position(codec_call* call, std::int32_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().position();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_remaining(codec_call* call, std::int32_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().remaining();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_seek(codec_call* call, std::int32_t value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().seek(value));
}
codec_status codec_v1_enter(codec_call* call) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().enter());
}
codec_status codec_v1_step(codec_call* call) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().step());
}
codec_status codec_v1_check_count(codec_call* call, std::int32_t count, std::uint32_t size) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().check_count(count, size));
}
codec_status codec_v1_read_status(codec_call* call) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().read_status());
}
codec_status codec_v1_write_status(codec_call* call) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_status());
}
void codec_v1_leave(codec_call* call) noexcept {
    if (ready(call) == CODEC_OK) (void)record(call, call->context.get().leave());
}
codec_status codec_v1_allocate(codec_call* call, std::uint64_t count, std::uint64_t size,
        std::uint32_t alignment, void** output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().allocate(count, size, alignment);
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_read_i8(codec_call* call, std::int8_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_i8();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_write_i8(codec_call* call, std::int8_t value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_i8(value));
}
codec_status codec_v1_read_u16(codec_call* call, std::uint16_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_u16();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_write_u16(codec_call* call, std::uint16_t value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_u16(value));
}
codec_status codec_v1_read_i32(codec_call* call, std::int32_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_i32();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_write_i32(codec_call* call, std::int32_t value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_i32(value));
}
codec_status codec_v1_read_i64(codec_call* call, std::int64_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_i64();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_write_i64(codec_call* call, std::int64_t value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_i64(value));
}
codec_status codec_v1_read_bool(codec_call* call, std::uint8_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_bool();
    if (!result) return record(call, result.error());
    *output = *result ? 1 : 0;
    return CODEC_OK;
}
codec_status codec_v1_write_bool(codec_call* call, std::uint8_t value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (value > 1) return codec_v1_fail(call, CODEC_INVALID_VALUE, 0);
    return record(call, call->context.get().write_bool(value != 0));
}
codec_status codec_v1_read_f32(codec_call* call, float* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_f32();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_write_f32(codec_call* call, float value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_f32(value));
}
codec_status codec_v1_read_f64(codec_call* call, double* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_f64();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_write_f64(codec_call* call, double value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_f64(value));
}
codec_status codec_v1_read_string(codec_call* call, codec_string* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    return store_text(call, call->context.get().read_string(), output);
}
codec_status codec_v1_write_string(codec_call* call, const codec_string* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    return record(call, call->context.get().write_string(text_view(*input)));
}
codec_status codec_v1_read_string8(codec_call* call, codec_string* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    return store_text(call, call->context.get().read_string8(), output);
}
codec_status codec_v1_write_string8(codec_call* call, const codec_string* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    return record(call, call->context.get().write_string8(text_view(*input)));
}
codec_status codec_v1_copy_string(codec_call* call, const codec_string* input, codec_string* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input || !output) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    return store_text(call, call->context.get().copy_string(text_view(*input)), output);
}
codec_status codec_v1_read_i8_array(codec_call* call, codec_i8_array* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_i8_array();
    if (!result) return record(call, result.error());
    if (!*result) { *output = {nullptr, -1}; return CODEC_OK; }
    if ((*result)->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    *output = {(*result)->data(), static_cast<std::int32_t>((*result)->size())};
    return CODEC_OK;
}
codec_status codec_v1_write_i8_array(codec_call* call, const codec_i8_array* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    std::optional<std::span<const std::int8_t>> value;
    if (input->size >= 0) value = std::span<const std::int8_t>{input->data, static_cast<std::size_t>(input->size)};
    return record(call, call->context.get().write_i8_array(value));
}
codec_status codec_v1_read_i32_array(codec_call* call, codec_i32_array* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_i32_array();
    if (!result) return record(call, result.error());
    if (!*result) { *output = {nullptr, -1}; return CODEC_OK; }
    if ((*result)->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    *output = {(*result)->data(), static_cast<std::int32_t>((*result)->size())};
    return CODEC_OK;
}
codec_status codec_v1_write_i32_array(codec_call* call, const codec_i32_array* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    std::optional<std::span<const std::int32_t>> value;
    if (input->size >= 0) value = std::span<const std::int32_t>{input->data, static_cast<std::size_t>(input->size)};
    return record(call, call->context.get().write_i32_array(value));
}
codec_status codec_v1_read_i64_array(codec_call* call, codec_i64_array* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_i64_array();
    if (!result) return record(call, result.error());
    if (!*result) { *output = {nullptr, -1}; return CODEC_OK; }
    if ((*result)->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    *output = {(*result)->data(), static_cast<std::int32_t>((*result)->size())};
    return CODEC_OK;
}
codec_status codec_v1_write_i64_array(codec_call* call, const codec_i64_array* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    std::optional<std::span<const std::int64_t>> value;
    if (input->size >= 0) value = std::span<const std::int64_t>{input->data, static_cast<std::size_t>(input->size)};
    return record(call, call->context.get().write_i64_array(value));
}
codec_status codec_v1_read_f32_array(codec_call* call, codec_f32_array* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_f32_array();
    if (!result) return record(call, result.error());
    if (!*result) { *output = {nullptr, -1}; return CODEC_OK; }
    if ((*result)->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    *output = {(*result)->data(), static_cast<std::int32_t>((*result)->size())};
    return CODEC_OK;
}
codec_status codec_v1_write_f32_array(codec_call* call, const codec_f32_array* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    std::optional<std::span<const float>> value;
    if (input->size >= 0) value = std::span<const float>{input->data, static_cast<std::size_t>(input->size)};
    return record(call, call->context.get().write_f32_array(value));
}
codec_status codec_v1_read_f64_array(codec_call* call, codec_f64_array* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_f64_array();
    if (!result) return record(call, result.error());
    if (!*result) { *output = {nullptr, -1}; return CODEC_OK; }
    if ((*result)->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    *output = {(*result)->data(), static_cast<std::int32_t>((*result)->size())};
    return CODEC_OK;
}
codec_status codec_v1_write_f64_array(codec_call* call, const codec_f64_array* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    std::optional<std::span<const double>> value;
    if (input->size >= 0) value = std::span<const double>{input->data, static_cast<std::size_t>(input->size)};
    return record(call, call->context.get().write_f64_array(value));
}
codec_status codec_v1_read_string_array(codec_call* call, codec_string_array* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_string_array();
    if (!result) return record(call, result.error());
    if (!*result) { *output = {nullptr, -1}; return CODEC_OK; }
    if ((*result)->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    auto storage = call->context.get().allocate((*result)->size(), sizeof(codec_string), alignof(codec_string));
    if (!storage) return record(call, storage.error());
    auto* values = static_cast<codec_string*>(*storage);
    for (std::size_t index = 0; index < (*result)->size(); ++index) {
        const auto& text = (**result)[index];
        if (text && text->size() > maximum_size) return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
        std::construct_at(values + index, codec_string{text ? text->data() : nullptr,
            text ? static_cast<std::int32_t>(text->size()) : -1});
    }
    *output = {values, static_cast<std::int32_t>((*result)->size())};
    return CODEC_OK;
}
codec_status codec_v1_write_string_array(codec_call* call, const codec_string_array* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!input) return invalid(call);
    if (const auto status = validate_view(call, input->data, input->size); status != CODEC_OK) return status;
    const auto limits = call->context.get().limits();
    if (input->size > 0 && (static_cast<std::size_t>(input->size) > limits.max_array_elements ||
        static_cast<std::size_t>(input->size) > limits.max_total_bytes / sizeof(std::optional<std::string_view>)))
        return codec_v1_fail(call, CODEC_LIMIT_EXCEEDED, 0);
    std::vector<std::optional<std::string_view>> values;
    if (input->size > 0) values.reserve(static_cast<std::size_t>(input->size));
    for (std::int32_t index = 0; index < input->size; ++index) {
        const auto& text = input->data[index];
        if (const auto status = validate_view(call, text.data, text.size); status != CODEC_OK) return status;
        values.push_back(text_view(text));
    }
    std::optional<std::span<const std::optional<std::string_view>>> value;
    if (input->size >= 0) value = values;
    return record(call, call->context.get().write_string_array(value));
}
codec_status codec_v1_read_binder(codec_call* call, codec_binder** output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_binder();
    if (!result) return record(call, result.error());
    if (!result->valid()) { *output = nullptr; return CODEC_OK; }
    auto storage = call->context.get().retain(sizeof(codec_binder), alignof(codec_binder));
    if (!storage) return record(call, storage.error());
    *output = std::construct_at(static_cast<codec_binder*>(*storage), codec_binder{*result});
    return CODEC_OK;
}
codec_status codec_v1_write_binder(codec_call* call, codec_binder* input) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_binder(input ? input->view : Component::Binder{}));
}
codec_status codec_v1_read_parcel_fd(codec_call* call, std::int32_t* output) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    if (!output) return invalid(call);
    auto result = call->context.get().read_parcel_fd();
    if (!result) return record(call, result.error());
    *output = *result;
    return CODEC_OK;
}
codec_status codec_v1_write_parcel_fd(codec_call* call, std::int32_t value) noexcept {
    if (const auto status = ready(call); status != CODEC_OK) return status;
    return record(call, call->context.get().write_parcel_fd(value));
}

} // extern "C"

namespace sdk::os {

std::expected<core::owned<CodecAbi::Call>, Component::Error> CodecAbi::Call::create(
        Parcel<> parcel, Codec<>::Configuration configuration) noexcept {
    auto context = Codec<>::Call::create(parcel, configuration);
    if (!context) return std::unexpected(std::move(context.error()));
    auto state = std::make_unique<codec_call>();
    state->context = std::move(*context);
    return core::owned<Call>::adopt(Call{state.release()});
}
std::expected<void, Component::Error> CodecAbi::Call::reset() const noexcept {
    const auto status = codec_v1_reset(call_);
    return checked(status, Component::Error{Component::Status::ok(), "reset codec call"});
}
std::expected<void, Component::Error> CodecAbi::Call::result(std::string_view operation) const noexcept {
    return checked(codec_v1_status(call_), Component::Error{Component::Status::ok(), operation});
}
std::expected<void, Component::Error> CodecAbi::Call::checked(codec_status status, Component::Error diagnostic) const noexcept {
    if (!call_) {
        diagnostic.code = Component::Status::invalid_argument();
        return std::unexpected(std::move(diagnostic));
    }
    if (call_->status == CODEC_OK && status != CODEC_OK) (void)codec_v1_fail(call_, status, 0);
    if (call_->status == CODEC_OK) return {};
    if (call_->error) copy_details(diagnostic, *call_->error);
    else diagnostic.code = Component::Status::invalid_abi();
    return std::unexpected(std::move(diagnostic));
}
void CodecAbi::Call::release() noexcept {
    const std::unique_ptr<codec_call> owner(std::exchange(call_, nullptr));
}

} // namespace sdk::os
