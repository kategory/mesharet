#include "core/greeting.hpp"
#include "core/versionInfo.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <print>
#include <string_view>

int main() {
    try {
        const auto greeting = mesharet::core::getGreeting();
        if (!greeting) {
            std::println(stderr, "FAIL: getGreeting() returned error: {}", greeting.error());
            return EXIT_FAILURE;
        }

        constexpr std::string_view expectedGreeting = "Hello World from mesharet (C++23 Core)!";
        if (*greeting != expectedGreeting) {
            std::println(stderr, "FAIL: expected '{}', got '{}'", expectedGreeting, *greeting);
            return EXIT_FAILURE;
        }

        if (mesharet::core::versionInfo::version.empty()) {
            std::println(stderr, "FAIL: versionInfo::version must not be empty");
            return EXIT_FAILURE;
        }

        std::println("PASS: mesharetCore v{} (commit {})", mesharet::core::versionInfo::version,
                     mesharet::core::versionInfo::gitCommit);
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::fputs("FAIL: unhandled exception: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputc('\n', stderr);
        return EXIT_FAILURE;
    } catch (...) {
        std::fputs("FAIL: unhandled unknown exception.\n", stderr);
        return EXIT_FAILURE;
    }
}
