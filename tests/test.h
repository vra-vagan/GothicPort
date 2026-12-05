#pragma once

#include <cstdio>
#include <string>
#include <vector>

namespace gptest {

struct Case {
    const char* name;
    void (*fn)();
};

struct Skip {
    std::string reason;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

}

#define GP_TEST(name)                                                  \
    static void name();                                                \
    static const ::gptest::Registrar name##_registrar(#name, &name);   \
    static void name()

#define GP_CHECK(cond)                                                                       \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            ++::gptest::failures();                                                          \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);    \
        }                                                                                    \
    } while (0)

#define GP_REQUIRE(cond)                                                                     \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            ++::gptest::failures();                                                          \
            std::fprintf(stderr, "%s:%d: REQUIRE failed: %s\n", __FILE__, __LINE__, #cond);  \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define GP_SKIP(reason) throw ::gptest::Skip{reason}
