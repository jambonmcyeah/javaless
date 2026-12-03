#include <javaless/app/activity.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <variant>

namespace {

// Drawing policy belongs to this example. The SDK exposes the actual mapped
// pixels and has no software drawing abstraction or rectangle-fill algorithm.
void fill_rectangle(std::span<std::byte> pixels, jl::graphics::Extent<> extent,
                    std::size_t stride_bytes, std::int32_t left, std::int32_t top,
                    std::int32_t right, std::int32_t bottom,
                    std::array<std::byte, 4> color) noexcept {
    left = std::clamp(left, 0, extent.width);
    top = std::clamp(top, 0, extent.height);
    right = std::clamp(right, 0, extent.width);
    bottom = std::clamp(bottom, 0, extent.height);
    for (auto y = top; y < bottom; ++y) {
        for (auto x = left; x < right; ++x) {
            const auto offset = static_cast<std::size_t>(y) * stride_bytes +
                                static_cast<std::size_t>(x) * 4;
            pixels[offset] = color[0];
            pixels[offset + 1] = color[1];
            pixels[offset + 2] = color[2];
            pixels[offset + 3] = color[3];
        }
    }
}

class DemoActivity final : public jl::app::Activity<> {
public:
    [[nodiscard]] jl::Status<> on_create(jl::ref<jl::content::Context<>> context) noexcept override {
        context_.emplace(context);
        return {};
    }

    [[nodiscard]] jl::Status<> on_draw(std::span<std::byte> pixels,
            jl::graphics::Extent<> extent, std::size_t stride_bytes) noexcept override {
        if (extent.width <= 0 || extent.height <= 0) {
            return std::unexpected(jl::Error<>{jl::ErrorCode<>::invalid_argument(),
                                             "Demo frame dimensions must be positive"});
        }
        const auto width = static_cast<std::size_t>(extent.width);
        const auto height = static_cast<std::size_t>(extent.height);
        constexpr auto maximum = std::numeric_limits<std::size_t>::max();
        if (width > maximum / 4 || stride_bytes < width * 4) {
            return std::unexpected(jl::Error<>{jl::ErrorCode<>::invalid_argument(),
                                             "Demo frame stride is smaller than its pixels"});
        }
        const auto row_bytes = width * 4;
        if (height - 1 > (maximum - row_bytes) / stride_bytes ||
            pixels.size() < (height - 1) * stride_bytes + row_bytes) {
            return std::unexpected(jl::Error<>{jl::ErrorCode<>::invalid_argument(),
                                             "Demo frame storage does not cover its pixels"});
        }

        constexpr std::array background{std::byte{20}, std::byte{24}, std::byte{35}, std::byte{255}};
        constexpr std::array normal{std::byte{38}, std::byte{192}, std::byte{176}, std::byte{255}};
        constexpr std::array toggled{std::byte{151}, std::byte{105}, std::byte{242}, std::byte{255}};
        constexpr std::array cross{std::byte{245}, std::byte{245}, std::byte{245}, std::byte{255}};
        fill_rectangle(pixels, extent, stride_bytes, 0, 0, extent.width, extent.height, background);
        const auto left = extent.width / 6;
        const auto right = extent.width - left;
        const auto top = extent.height / 3;
        const auto bottom = static_cast<std::int32_t>(2LL * extent.height / 3);
        fill_rectangle(pixels, extent, stride_bytes, left, top, right, bottom,
                       toggled_ ? toggled : normal);
        const auto cross_left = std::max(left, extent.width / 2 - 3);
        const auto cross_right = std::min(right, extent.width / 2 + 4);
        const auto cross_top = std::max(top, extent.height / 2 - 3);
        const auto cross_bottom = std::min(bottom, extent.height / 2 + 4);
        fill_rectangle(pixels, extent, stride_bytes, cross_left, top, cross_right, bottom, cross);
        fill_rectangle(pixels, extent, stride_bytes, left, cross_top, right, cross_bottom, cross);
        return {};
    }

    [[nodiscard]] jl::Result<bool, jl::Error<>> on_input(jl::ref<const jl::view::InputEvent<>> event) noexcept override {
        const auto* motion = std::get_if<jl::view::MotionEvent<>>(&*event);
        if (motion == nullptr) {
            return false;
        }
        if (motion->action != jl::view::MotionAction<>::down) {
            return true;
        }
        if (!context_) {
            return std::unexpected(jl::Error<>{
                jl::ErrorCode<>::invalid_state(), "Input requires an active demo context"});
        }
        toggled_ = !toggled_;
        if (auto result = (*context_)->window()->redraw(); !result) {
            return std::unexpected(result.error());
        }
        return true;
    }

    [[nodiscard]] jl::Result<bool, jl::Error<>> on_back() noexcept override {
        if (!context_) {
            return std::unexpected(jl::Error<>{
                jl::ErrorCode<>::invalid_state(), "Back requires an active demo context"});
        }
        if (auto result = (*context_)->finish(); !result) {
            return std::unexpected(result.error());
        }
        return true;
    }

    [[nodiscard]] jl::Status<> on_destroy() noexcept override {
        context_.reset();
        return {};
    }

private:
    std::optional<jl::ref<jl::content::Context<>>> context_;
    bool toggled_ = false;
};

} // namespace

int main(int argc, char** argv) noexcept {
    return jl::app::run(argc, argv, std::make_unique<DemoActivity>());
}
