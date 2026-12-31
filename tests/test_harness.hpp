#pragma once

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace igfx::test {

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> cases;
    return cases;
}

inline int& CurrentFailures() {
    static int failures = 0;
    return failures;
}

inline int RegisterTest(const char* name, void (*fn)()) {
    Registry().push_back({name, fn});
    return 0;
}

template <typename T, typename = void>
struct IsStreamable : std::false_type {};

template <typename T>
struct IsStreamable<T, std::void_t<decltype(std::declval<std::ostream&>() << std::declval<const T&>())>>
    : std::true_type {};

template <typename T>
inline std::string FormatValue(const T& val) {
    if constexpr (IsStreamable<T>::value) {
        std::ostringstream oss;
        oss << val;
        return oss.str();
    } else {
        return "<non-streamable>";
    }
}

inline void RecordFailure(const char* file, int line, const std::string& msg) {
    ++CurrentFailures();
    std::cerr << "  [FAIL] " << file << ":" << line << " - " << msg << "\n";
}

inline int RunAllTests() {
    int failed_tests = 0;
    const auto& cases = Registry();
    std::cout << "Running " << cases.size() << " test(s)...\n";
    for (const auto& tc : cases) {
        CurrentFailures() = 0;
        tc.fn();
        if (CurrentFailures() == 0) {
            std::cout << "[PASS] " << tc.name << "\n";
        } else {
            ++failed_tests;
            std::cout << "[FAIL] " << tc.name << " (" << CurrentFailures() << " assertion(s) failed)\n";
        }
    }
    std::cout << (cases.size() - failed_tests) << "/" << cases.size() << " test(s) passed.\n";
    return failed_tests == 0 ? 0 : 1;
}

}  // namespace igfx::test

#define IGFX_TEST(Name) \
    static void IgfxTest_##Name(); \
    [[maybe_unused]] static int igfx_reg_##Name = ::igfx::test::RegisterTest(#Name, &IgfxTest_##Name); \
    static void IgfxTest_##Name()

#define IGFX_EXPECT_TRUE(cond) \
    do { \
        if (!(cond)) { \
            ::igfx::test::RecordFailure(__FILE__, __LINE__, std::string("expected true: ") + #cond); \
        } \
    } while (0)

#define IGFX_EXPECT_EQ(a, b) \
    do { \
        const auto& _igfx_a = (a); \
        const auto& _igfx_b = (b); \
        if (!(_igfx_a == _igfx_b)) { \
            ::igfx::test::RecordFailure( \
                __FILE__, __LINE__, \
                std::string("expected ") + #a + " == " + #b + " (got " + \
                    ::igfx::test::FormatValue(_igfx_a) + " vs " + \
                    ::igfx::test::FormatValue(_igfx_b) + ")"); \
        } \
    } while (0)

#define IGFX_EXPECT_NEAR(a, b, eps) \
    do { \
        const double _igfx_da = static_cast<double>(a); \
        const double _igfx_db = static_cast<double>(b); \
        const double _igfx_eps = static_cast<double>(eps); \
        if (std::fabs(_igfx_da - _igfx_db) > _igfx_eps) { \
            ::igfx::test::RecordFailure( \
                __FILE__, __LINE__, \
                std::string("expected |") + #a + " - " + #b + "| <= " + #eps + " (got " + \
                    ::igfx::test::FormatValue(_igfx_da) + " vs " + \
                    ::igfx::test::FormatValue(_igfx_db) + ")"); \
        } \
    } while (0)

#define IGFX_RUN_TESTS() ::igfx::test::RunAllTests()
