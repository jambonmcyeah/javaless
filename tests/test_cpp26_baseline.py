"""Exercise the public language guard with the selected real host Clang."""

from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).absolute().parents[1]
SOURCE = r'''
#include <javaless/core/build.hpp>
#include <expected>
#include <string>
#include <utility>

static_assert(__cplusplus >= 202400L);

class [[clang::trivial_abi]] Identity {
public:
    explicit Identity(int value) noexcept : value_(value) {}
    Identity(const Identity&) noexcept = delete;
    Identity(Identity&& other) noexcept : value_(std::exchange(other.value_, -1)) {}
    ~Identity() noexcept {}
    [[clang::always_inline]] inline int value() const noexcept { return value_; }
private:
    int value_;
};

std::expected<int, std::string> advance(int value) noexcept {
    if (value < 0) return std::unexpected(std::string("negative"));
    return value + 1;
}

int main() noexcept {
    Identity identity{41};
    auto moved = std::move(identity);
    const auto value = advance(moved.value());
    const auto error = advance(-1);
    return identity.value() == -1 && value && *value == 42 &&
           !error && error.error() == "negative" ? 0 : 1;
}
'''


class Cpp26BaselineTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.compiler = os.environ.get("CXX") or shutil.which("clang++-21") or shutil.which("clang++")
        if not cls.compiler:
            raise unittest.SkipTest("Set CXX to the host Clang used by the SDK tests")

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="cpp26-baseline-", dir=os.environ.get("TEST_TMPDIR"))
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)
        self.source = self.directory / "probe.cpp"
        self.source.write_text(SOURCE)

    def compile(self, standard, *, syntax_only=False):
        command = [self.compiler, f"-std={standard}", "-O1", "-Wall", "-Wextra", "-Werror",
                   "-Wignored-attributes", "-pedantic", "-I" + str(ROOT / "include"), str(self.source)]
        if syntax_only:
            command.append("-fsyntax-only")
        else:
            command += ["-o", str(self.directory / "probe")]
        return subprocess.run(command, cwd=ROOT, text=True, capture_output=True, timeout=30)

    def test_cpp26_public_guard_and_required_facilities(self):
        compiled = self.compile("c++2c")
        self.assertEqual(compiled.returncode, 0, compiled.stderr)
        executed = subprocess.run([str(self.directory / "probe")], cwd=ROOT,
                                  text=True, capture_output=True, timeout=10)
        self.assertEqual(executed.returncode, 0, executed.stderr)

    def test_cpp23_is_rejected_by_the_public_guard(self):
        compiled = self.compile("c++23", syntax_only=True)
        self.assertNotEqual(compiled.returncode, 0)
        self.assertIn("javaless requires C++26", compiled.stderr)


if __name__ == "__main__":
    unittest.main()
