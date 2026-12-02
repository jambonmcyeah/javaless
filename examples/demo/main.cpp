#include <javaless/app/activity.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <variant>

namespace {

class DemoActivity final : public javaless::app::Activity<> {
public:
    [[nodiscard]] javaless::Status<> on_create(javaless::ref<javaless::content::Context<>> context) noexcept override {
        context_.emplace(context);
        return {};
    }

    [[nodiscard]] javaless::Status<> on_draw(javaless::ref<javaless::graphics::Canvas<>> canvas) noexcept override {
        using Color = javaless::graphics::Color<>;
        canvas->clear(Color{20, 24, 35});
        const auto extent = canvas->extent();
        const auto left = extent.width / 6;
        const auto right = extent.width - left;
        const auto top = extent.height / 3;
        const auto bottom = static_cast<std::int32_t>(2LL * extent.height / 3);
        canvas->fill_rect({left, top, right - left, bottom - top},
                         toggled_ ? Color{151, 105, 242} : Color{38, 192, 176});
        const auto cross_left = std::max(left, extent.width / 2 - 3);
        const auto cross_right = std::min(right, extent.width / 2 + 4);
        const auto cross_top = std::max(top, extent.height / 2 - 3);
        const auto cross_bottom = std::min(bottom, extent.height / 2 + 4);
        canvas->fill_rect({cross_left, top, cross_right - cross_left, bottom - top},
                         Color{245, 245, 245});
        canvas->fill_rect({left, cross_top, right - left, cross_bottom - cross_top},
                         Color{245, 245, 245});
        return {};
    }

    [[nodiscard]] javaless::Result<bool, javaless::Error<>> on_input(javaless::ref<const javaless::view::InputEvent<>> event) noexcept override {
        const auto* motion = std::get_if<javaless::view::MotionEvent<>>(&*event);
        if (motion == nullptr) {
            return false;
        }
        if (motion->action != javaless::view::MotionAction<>::down) {
            return true;
        }
        if (!context_) {
            return std::unexpected(javaless::Error<>{
                javaless::ErrorCode<>::invalid_state(), "Input requires an active demo context"});
        }
        toggled_ = !toggled_;
        if (auto result = (*context_)->window()->redraw(); !result) {
            return std::unexpected(result.error());
        }
        return true;
    }

    [[nodiscard]] javaless::Result<bool, javaless::Error<>> on_back() noexcept override {
        if (!context_) {
            return std::unexpected(javaless::Error<>{
                javaless::ErrorCode<>::invalid_state(), "Back requires an active demo context"});
        }
        if (auto result = (*context_)->finish(); !result) {
            return std::unexpected(result.error());
        }
        return true;
    }

    [[nodiscard]] javaless::Status<> on_destroy() noexcept override {
        context_.reset();
        return {};
    }

private:
    std::optional<javaless::ref<javaless::content::Context<>>> context_;
    bool toggled_ = false;
};

} // namespace

int main(int argc, char** argv) noexcept {
    return javaless::app::run(argc, argv, std::make_unique<DemoActivity>());
}
