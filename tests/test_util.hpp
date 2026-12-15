#pragma once

// Small test harness with no dependencies.
//
//   TEST(name) { CHECK(cond); CHECK_EQ(a, b); }
//   int main() { return testing_util::run_all_tests(); }
//
// A failed CHECK is recorded and the test keeps going. Exit code is 1 if any test failed.

#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace testing_util {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& failures_in_current_test() {
    static int n = 0;
    return n;
}

struct Registrar {
    Registrar(const std::string& name, std::function<void()> fn) {
        registry().push_back({name, std::move(fn)});
    }
};

template <typename A, typename B>
void check_eq(const A& a, const B& b, const char* sa, const char* sb, const char* file, int line) {
    if (!(a == b)) {
        std::ostringstream os;
        os << "    " << file << ":" << line << ": CHECK_EQ(" << sa << ", " << sb << ") failed\n"
           << "      left:  " << a << "\n      right: " << b << "\n";
        std::cerr << os.str();
        ++failures_in_current_test();
    }
}

inline int run_all_tests() {
    int failed = 0;
    for (const auto& t : registry()) {
        failures_in_current_test() = 0;
        try {
            t.fn();
        } catch (const std::exception& e) {
            std::cerr << "    uncaught exception: " << e.what() << "\n";
            ++failures_in_current_test();
        } catch (...) {
            std::cerr << "    uncaught non-standard exception\n";
            ++failures_in_current_test();
        }
        if (failures_in_current_test() == 0) {
            std::cout << "[  OK  ] " << t.name << "\n";
        } else {
            std::cout << "[ FAIL ] " << t.name << "\n";
            ++failed;
        }
    }
    std::cout << (registry().size() - failed) << "/" << registry().size() << " tests passed\n";
    return failed == 0 ? 0 : 1;
}

}  // namespace testing_util

#define TEST(name)                                                                  \
    static void test_##name();                                                      \
    static ::testing_util::Registrar registrar_##name(#name, test_##name);          \
    static void test_##name()

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::cerr << "    " << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed\n"; \
            ++::testing_util::failures_in_current_test();                           \
        }                                                                           \
    } while (0)

#define CHECK_EQ(a, b) ::testing_util::check_eq((a), (b), #a, #b, __FILE__, __LINE__)
