#pragma once
// A very small test harness: TEST(name) { CHECK(expr); }
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

namespace test {
struct Case {
    const char* name;
    void (*fn)();
};
inline std::vector<Case>& cases() {
    static std::vector<Case> c;
    return c;
}
inline int failures = 0;
struct Register {
    Register(const char* n, void (*f)()) { cases().push_back({n, f}); }
};
inline int runAll() {
    for (const Case& c : cases()) {
        const int before = failures;
        c.fn();
        std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", c.name);
    }
    std::printf("%zu tests, %d failed checks\n", cases().size(), failures);
    return failures ? 1 : 0;
}
} // namespace test

#define TEST(name)                                          \
    static void name();                                     \
    static const test::Register register_##name(#name, name); \
    static void name()
#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            ++test::failures;                                              \
            std::printf("  %s:%d: CHECK(%s)\n", __FILE__, __LINE__, #expr); \
        }                                                                  \
    } while (0)
#define CHECK_NEAR(a, b) CHECK(std::fabs((a) - (b)) < 1e-4f)
