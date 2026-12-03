#include <javaless/app/activity.hpp>

#include <array>
#include <cstddef>
#include <memory>
#include <variant>

namespace {

class DemoActivity final : public jl::app::Activity<> {
public:
    [[nodiscard]] Status on_create(jl::content::Context<> context) noexcept override {
        context_ = context;
        return {};
    }

    [[nodiscard]] Status on_draw(jl::graphics::RgbaFrame<> frame) noexcept override {
        if (!frame.valid()) {
            return std::unexpected(Error{Error::Code::invalid_argument(), "Invalid demo RGBA frame"});
        }
        // The demo paints its own pixels. The SDK supplies only the borrowed
        // NDK-backed mapping; it does not implement a replacement Canvas API.
        const auto extent = frame.extent;
        const auto left = extent.width / 6;
        const auto right = extent.width - left;
        const auto top = extent.height / 3;
        const auto bottom = static_cast<std::int32_t>(2LL * extent.height / 3);
        for (std::int32_t y = 0; y < extent.height; ++y) {
            for (std::int32_t x = 0; x < extent.width; ++x) {
                std::array<unsigned char, 4> color{20, 24, 35, 255};
                if (x >= left && x < right && y >= top && y < bottom) {
                    color = toggled_ ? std::array<unsigned char, 4>{151, 105, 242, 255}
                                     : std::array<unsigned char, 4>{38, 192, 176, 255};
                    if ((x >= extent.width / 2 - 3 && x < extent.width / 2 + 4) ||
                        (y >= extent.height / 2 - 3 && y < extent.height / 2 + 4)) {
                        color = {245, 245, 245, 255};
                    }
                }
                const auto offset = static_cast<std::size_t>(y) * frame.stride_bytes +
                                    static_cast<std::size_t>(x) * 4;
                for (std::size_t channel = 0; channel < color.size(); ++channel)
                    frame.pixels[offset + channel] = static_cast<std::byte>(color[channel]);
            }
        }
        return {};
    }

    [[nodiscard]] Result<bool> on_input(const jl::view::InputEvent& event) noexcept override {
        const auto* motion = std::get_if<jl::view::MotionEvent>(&event);
        if (!motion) return false;
        if (motion->action != jl::view::MotionAction::down) return true;
        toggled_ = !toggled_;
        if (auto result = context_.window().redraw(); !result)
            return std::unexpected(result.error());
        return true;
    }

    [[nodiscard]] Result<bool> on_back() noexcept override {
        if (auto result = context_.finish(); !result) return std::unexpected(result.error());
        return true;
    }

    [[nodiscard]] Status on_destroy() noexcept override {
        context_.release();
        return {};
    }

private:
    jl::content::Context<> context_;
    bool toggled_ = false;
};

} // namespace

int main(int argc, char** argv) noexcept {
    return jl::app::run<jl::DefaultBackend>(argc, argv, std::make_unique<DemoActivity>());
}
