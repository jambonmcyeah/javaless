// SPDX-License-Identifier: Apache-2.0
#include <utils/RefBase.h>
#include <utils/String16.h>
#include <utils/String8.h>
#include <utils/Thread.h>
#include <utils/Vector.h>

#include <atomic>
#include <cstdio>
#include <string_view>

namespace {
int checks = 0;
int failures = 0;

void check(bool condition, const char* description) noexcept {
    ++checks;
    if (condition) return;
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", description);
}

class RefProbe final : public android::RefBase {
public:
    explicit RefProbe(bool& destroyed) noexcept : destroyed_(destroyed) {}
    ~RefProbe() noexcept override { destroyed_ = true; }

private:
    bool& destroyed_;
};

class NativeThread final : public android::Thread {
public:
    explicit NativeThread(std::atomic<int>& calls) noexcept : Thread(false), calls_(calls) {}

private:
    bool threadLoop() noexcept override {
        calls_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    std::atomic<int>& calls_;
};
}  // namespace

int main() noexcept {
    // Unexpected exceptions from the imported dependency are intentionally fatal.
    bool destroyed = false;
    android::wp<RefProbe> weak;
    {
        auto strong = android::sp<RefProbe>::make(destroyed);
        weak = strong;
        check(weak.promote().get() == strong.get(), "weak promotion preserves live object");
        check(!destroyed, "strong owner retains object");
    }
    check(destroyed, "last strong owner destroys object");
    check(!weak.promote(), "expired weak reference cannot resurrect object");

    const android::String16 utf16(u"A\u03a9\U0001f680");
    const android::String8 utf8(utf16);
    check(utf16.size() == 4, "UTF-16 supplementary character uses surrogate pair");
    check(std::string_view(utf8.c_str(), utf8.size()) == "A\xce\xa9\xf0\x9f\x9a\x80",
          "String8 encodes real UTF-8");
    check(android::String16(utf8) == utf16, "UTF conversion round trips");

    android::Vector<int> numbers;
    check(numbers.add(7) == 0, "Vector appends first value");
    check(numbers.insertAt(3, 0) == 0, "Vector inserts before existing value");
    check(numbers.size() == 2 && numbers[0] == 3 && numbers[1] == 7,
          "Vector retains ordering");
    numbers.removeAt(0);
    check(numbers.size() == 1 && numbers[0] == 7, "Vector removes selected value");

    std::atomic<int> calls{0};
    auto thread = android::sp<NativeThread>::make(calls);
    const auto started = thread->run("javaless-utils");
    check(started == android::OK, "native pthread starts");
    if (started == android::OK) {
        check(thread->join() == android::OK, "native pthread joins");
        check(calls.load(std::memory_order_relaxed) == 1, "native thread executes once");
    }
    std::printf("libutils: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
