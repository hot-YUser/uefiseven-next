#pragma once

#include <cstdlib>
#include <format>
#include <iostream>
#include <source_location>
#include <string_view>

namespace uefiseven_test {

inline int g_failures = 0;
inline int g_checks = 0;

inline void check_impl(
    bool cond,
    std::string_view expr,
    std::string_view msg = "",
    std::source_location loc = std::source_location::current()) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::cerr << std::format(
            "[FAIL] {}:{} ({}): {}",
            loc.file_name(), loc.line(), expr, msg.empty() ? "assertion failed" : msg)
                  << "\n";
    }
}

#define CHECK(cond) ::uefiseven_test::check_impl(static_cast<bool>(cond), #cond)
#define CHECK_MSG(cond, msg) ::uefiseven_test::check_impl(static_cast<bool>(cond), #cond, (msg))
#define REQUIRE(cond)                                                 \
    do {                                                              \
        ::uefiseven_test::check_impl(static_cast<bool>(cond), #cond); \
        if (!(cond)) {                                                \
            return;                                                   \
        }                                                             \
    } while (false)

inline int finish(std::string_view suite) {
    if (g_failures == 0) {
        std::cout << std::format("[PASS] {} ({} checks)\n", suite, g_checks);
        return 0;
    }
    std::cerr << std::format("[FAIL] {} ({} failed / {} checks)\n", suite, g_failures, g_checks);
    return 1;
}

} // namespace uefiseven_test
