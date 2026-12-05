#include "test.h"

#include <cstdlib>
#include <cstring>

int main() {
    int failed = 0;
    int skipped = 0;
    const char* only = std::getenv("GP_TEST_ONLY");
    for (const auto& c : gptest::registry()) {
        if (only && !std::strstr(c.name, only)) continue;
        const int before = gptest::failures();
        try {
            c.fn();
        } catch (const gptest::Skip& skip) {
            std::printf("[ SKIP ] %s (%s)\n", c.name, skip.reason.c_str());
            ++skipped;
            continue;
        }
        const bool ok = gptest::failures() == before;
        std::printf("[ %s ] %s\n", ok ? " OK " : "FAIL", c.name);
        failed += ok ? 0 : 1;
    }
    std::printf("%zu tests, %d failed, %d skipped\n", gptest::registry().size(), failed, skipped);
    return failed == 0 ? 0 : 1;
}
