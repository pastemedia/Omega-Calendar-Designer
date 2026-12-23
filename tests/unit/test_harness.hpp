#pragma once

#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace omega::test {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) {
        registry().push_back({name, std::move(fn)});
    }
};

inline void fail(const char* expr, const char* file, int line) {
    std::ostringstream oss;
    oss << file << ":" << line << ": assertion failed: " << expr;
    throw std::runtime_error(oss.str());
}

} // namespace omega::test

#define OMEGA_TEST(name)                                                                           \
    static void test_fn_##name();                                                                  \
    static ::omega::test::Registrar test_reg_##name(#name, test_fn_##name);                        \
    static void test_fn_##name()

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) ::omega::test::fail(#expr, __FILE__, __LINE__);                               \
    } while (0)
