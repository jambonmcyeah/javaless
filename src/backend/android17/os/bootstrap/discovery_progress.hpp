#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace backend::android17::os::detail {

using DiscoveryObserver = std::function<void(std::string_view)>;

// Only diagnostic metadata goes through this sink, never Parcel/DEX contents.
// Observers run synchronously; failures in an observer cannot change discovery.
inline void ObserveDiscovery(const DiscoveryObserver& observer, std::string_view line) noexcept {
    if (!observer) return;
    try {
        observer(line);
    } catch (...) {
    }
}

inline std::string DiscoveryField(std::string_view value) {
    constexpr std::size_t limit = 256;
    std::string result(value.substr(0, limit));
    for (char& byte : result) {
        const auto character = static_cast<unsigned char>(byte);
        if (character <= 0x20 || character == 0x7f) byte = '_';
    }
    if (value.size() > limit) result += "...";
    return result;
}

class DiscoveryDiagnostics {
public:
    static constexpr std::size_t kMaxRetainedLines = 128;
    static constexpr std::size_t kMaxLiveLines = 4096;
    static constexpr std::size_t kMaxLineBytes = 1024;

    explicit DiscoveryDiagnostics(std::vector<std::string>* output,
                                  DiscoveryObserver observer = {})
        : output_(output), observer_(std::move(observer)) {
        if (output_) output_->clear();
    }

    void Add(std::string line) noexcept {
        try {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started_).count();
            line += " elapsed_ms=" + std::to_string(elapsed);
            for (char& byte : line) {
                const auto character = static_cast<unsigned char>(byte);
                if (character < 0x20 || character == 0x7f) byte = ' ';
            }
            if (line.size() > kMaxLineBytes) {
                line.resize(kMaxLineBytes - 3);
                line += "...";
            }
            if (output_) {
                if (output_->size() < kMaxRetainedLines) output_->push_back(line);
                else output_->back() = "event=framework_layout_diagnostics_omitted omitted_lines=" +
                    std::to_string(++retained_omitted_ + 1);
            }
            if (live_lines_ < kMaxLiveLines) {
                ++live_lines_;
                ObserveDiscovery(observer_, line);
            } else if (!live_limit_reported_) {
                live_limit_reported_ = true;
                ObserveDiscovery(observer_, "event=framework_layout_progress_limited max_lines=4096");
            }
        } catch (...) {
            // Logging is observational, including under memory pressure.
        }
    }

    [[nodiscard]] DiscoveryObserver observer() {
        return [this](std::string_view line) { Add(std::string(line)); };
    }

private:
    std::vector<std::string>* output_;
    DiscoveryObserver observer_;
    std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
    std::size_t retained_omitted_ = 0;
    std::size_t live_lines_ = 0;
    bool live_limit_reported_ = false;
};

// A begin record is delivered before entering the potentially blocking call.
// End means the scope exited, including a failed operation or exception; only
// the caller's existing result/error records establish success.
class DiscoveryStage {
public:
    DiscoveryStage(DiscoveryObserver observer, std::string_view stage, std::string details = {})
        : observer_(std::move(observer)), stage_(stage), details_(std::move(details)) {
        ObserveDiscovery(observer_, "event=framework_layout_stage stage=" + stage_ +
                         " phase=begin" + details_);
    }
    ~DiscoveryStage() { Finish(); }
    DiscoveryStage(const DiscoveryStage&) = delete;
    DiscoveryStage& operator=(const DiscoveryStage&) = delete;

    void Finish(std::string_view extra = {}) noexcept {
        if (finished_) return;
        finished_ = true;
        if (!observer_) return;
        try {
            const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started_).count();
            ObserveDiscovery(observer_, "event=framework_layout_stage stage=" + stage_ +
                             " phase=end duration_ms=" + std::to_string(duration) + details_ +
                             std::string(extra));
        } catch (...) {
        }
    }

private:
    DiscoveryObserver observer_;
    std::string stage_;
    std::string details_;
    std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
    bool finished_ = false;
};

}  // namespace backend::android17::os::detail
