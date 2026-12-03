#include "bootstrap/discovery_progress.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main() {
    std::vector<std::string> retained;
    std::vector<std::string> live;
    bool operation_started = false;
    execapp::DiscoveryDiagnostics diagnostics(&retained, [&](std::string_view line) {
        if (line.find("phase=begin") != std::string_view::npos) assert(!operation_started);
        live.emplace_back(line);
    });
    {
        execapp::DiscoveryStage stage(diagnostics.observer(), "blocking_call", " owner=Example");
        assert(live.size() == 1); // Visible before the operation or scope completes.
        assert(live.front().find("phase=begin") != std::string::npos);
        operation_started = true;
        stage.Finish(" bytes=42");
        assert(live.size() == 2);
        assert(live.back().find("phase=end duration_ms=") != std::string::npos);
        assert(live.back().find("bytes=42") != std::string::npos);
    }
    assert(live.size() == 2); // Explicit finish and destructor cannot duplicate it.
    for (std::size_t i = 0; i < execapp::DiscoveryDiagnostics::kMaxRetainedLines + 10; ++i)
        diagnostics.Add("event=progress index=" + std::to_string(i));
    assert(retained.size() == execapp::DiscoveryDiagnostics::kMaxRetainedLines);
    assert(live.size() > retained.size()); // A full retained log cannot silence live progress.
    diagnostics.Add("event=unsafe\ncontrol\t" + std::string(2048, 'x'));
    assert(live.back().size() <= execapp::DiscoveryDiagnostics::kMaxLineBytes);
    assert(live.back().find_first_of("\n\r\t") == std::string::npos);
    assert(execapp::DiscoveryField("source with\ncontrols") == "source_with_controls");
    for (std::size_t i = 0; i < execapp::DiscoveryDiagnostics::kMaxLiveLines + 10; ++i)
        diagnostics.Add("event=progress");
    assert(live.size() == execapp::DiscoveryDiagnostics::kMaxLiveLines + 1);
    assert(live.back().find("progress_limited") != std::string::npos);
    std::size_t streamed = 0;
    execapp::DiscoveryDiagnostics no_retention(nullptr, [&](std::string_view) { ++streamed; });
    no_retention.Add("event=still_visible");
    assert(streamed == 1);
    execapp::DiscoveryDiagnostics throwing(nullptr, [](std::string_view) { throw std::runtime_error("observer"); });
    { execapp::DiscoveryStage stage(throwing.observer(), "observer_failure"); }
    throwing.Add("event=observer_failure"); // Observer exceptions do not affect discovery.
    std::cout << "Discovery progress: live ordering, bounds, sanitization and observer isolation passed\n";
}
