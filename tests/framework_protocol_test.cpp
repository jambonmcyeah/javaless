#include "backend/android17/os/protocol/framework_protocol.hpp"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
int checks = 0;
int failures = 0;
void Check(bool condition, const char* text) {
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", text); }
}
}

int main() {
    using namespace backend::android17::os::detail;
    std::string error;
    auto ids = PinnedFrameworkTransactions();
    Check(ValidateFrameworkTransactions(ids, &error), "pinned profile has unambiguous codes");
    bool uninitialized = false;
    try { (void)FrameworkCode(FrameworkMethod::ActivityManagerAttachApplication); }
    catch (const std::logic_error&) { uninitialized = true; }
    Check(uninitialized, "no uninitialized dispatch or implicit pinned fallback");
    auto invalid = ids;
    invalid[0] = 0;
    Check(!InstallFrameworkProtocol(invalid, &error), "invalid install does not publish a table");
    invalid = ids;
    invalid[0] = 0x01000000U;
    Check(!ValidateFrameworkTransactions(invalid, &error), "reject Binder metadata/out-of-range codes");
    invalid = ids;
    invalid[1] = invalid[0];
    Check(!ValidateFrameworkTransactions(invalid, &error), "reject duplicate code within one interface");
    // Both outgoing and incoming IDs shift. This models the observed OEM
    // difference without sending any exploratory transaction to Android.
    for (auto& code : ids) code += 100;
    Check(ValidateFrameworkTransactions(ids, &error), "accept shifted per-device method numbering");
    Check(InstallFrameworkProtocol(ids, &error), "install captured profile once");
    for (std::size_t i = 0; i < ids.size(); ++i) {
        Check(FrameworkCode(static_cast<FrameworkMethod>(i)) == ids[i], "lookup returns captured code");
        Check(std::strcmp(FrameworkMethodName(kFrameworkMethodSpecs[i].descriptor, ids[i]),
                          kFrameworkMethodSpecs[i].method) == 0,
              "incoming method lookup uses descriptor and captured code");
    }
    Check(std::strcmp(FrameworkMethodName("android.app.IActivityManager", 29), "unknown") == 0,
          "old pinned number cannot masquerade as actual attachApplication");
    Check(std::strcmp(FrameworkMethodName("unrelated.Interface", ids[0]), "unknown") == 0,
          "equal codes in a different descriptor do not alias");
    Check(!InstallFrameworkProtocol(PinnedFrameworkTransactions(), &error),
          "table cannot be replaced after worker startup");
    Check(FrameworkCode(FrameworkMethod::ActivityManagerAttachApplication) == ids[0],
          "rejected reinstall leaves original table unchanged");
    std::printf("framework_protocol_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
