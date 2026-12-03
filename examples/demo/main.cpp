#include <sdk/app/activity.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <variant>

namespace {

class DemoActivity final : public sdk::app::Activity {
public:
    [[nodiscard]] core::Status on_create(sdk::content::Context& context) override {
        context_ = &context;
        return {};
    }

    [[nodiscard]] core::Status on_draw(sdk::graphics::RgbaFrame frame) noexcept override {
        if (!frame.valid()) {
            return std::unexpected(core::Error{core::ErrorCode::invalid_argument, "Demo frame is invalid"});
        }
        // The application owns this pixel loop. The SDK only supplies a
        // borrowed mapping of an Android hardware buffer for this callback.
        const auto width = frame.extent.width;
        const auto height = frame.extent.height;
        const auto left = width / 6;
        const auto right = width - left;
        const auto top = height / 3;
        const auto bottom = static_cast<std::int32_t>(2LL * height / 3);
        for (std::int32_t y = 0; y < height; ++y) {
            auto row = frame.pixels.subspan(static_cast<std::size_t>(y) * frame.stride_bytes,
                                            static_cast<std::size_t>(width) * 4);
            for (std::int32_t x = 0; x < width; ++x) {
                std::array<std::uint8_t, 4> color{20, 24, 35, 255};
                if (x >= left && x < right && y >= top && y < bottom) {
                    color = toggled_ ? std::array<std::uint8_t, 4>{151, 105, 242, 255}
                                     : std::array<std::uint8_t, 4>{38, 192, 176, 255};
                    if ((x >= width / 2 - 3 && x < width / 2 + 4) ||
                        (y >= height / 2 - 3 && y < height / 2 + 4)) color = {245, 245, 245, 255};
                }
                const auto pixel = static_cast<std::size_t>(x) * 4;
                for (std::size_t channel = 0; channel < color.size(); ++channel) {
                    row[pixel + channel] = static_cast<std::byte>(color[channel]);
                }
            }
        }
        return {};
    }

    [[nodiscard]] core::Result<bool> on_input(const sdk::view::InputEvent& event) noexcept override {
        const auto* motion = std::get_if<sdk::view::MotionEvent>(&event);
        if (motion == nullptr) {
            return false;
        }
        if (motion->action != sdk::view::MotionAction::down()) {
            return true;
        }
        toggled_ = !toggled_;
        if (auto result = context_->window().redraw(); !result) {
            return std::unexpected(result.error());
        }
        return true;
    }

    [[nodiscard]] core::Result<bool> on_back() noexcept override {
        if (auto result = context_->finish(); !result) {
            return std::unexpected(result.error());
        }
        return true;
    }

    [[nodiscard]] core::Status on_destroy() override {
        context_ = nullptr;
        return {};
    }

private:
    sdk::content::Context* context_ = nullptr; // Borrowed from the activity session.
    bool toggled_ = false;
};

} // namespace

int main(int argc, char** argv) {
    return sdk::app::run(argc, argv, std::make_unique<DemoActivity>());
}
