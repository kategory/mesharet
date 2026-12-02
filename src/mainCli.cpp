#include "core/greeting.hpp"
#include "platform/notifier.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <print>

int main() {
    try {
        const auto greeting = mesharet::core::getGreeting();
        if (!greeting) {
            std::println(stderr, "Error: {}", greeting.error());
            return EXIT_FAILURE;
        }

        const auto notifier = mesharet::platform::createConsoleNotifier();
        const auto result = notifier->notify("mesharet", *greeting);
        if (!result) {
            std::println(stderr, "Error: {}", result.error());
            return EXIT_FAILURE;
        }

        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::fputs("Fatal error: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputc('\n', stderr);
        return EXIT_FAILURE;
    } catch (...) {
        std::fputs("Fatal unknown error.\n", stderr);
        return EXIT_FAILURE;
    }
}
