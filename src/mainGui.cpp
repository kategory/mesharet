#include "core/interactionModel.hpp"
#include "platform/desktopApp.hpp"
#include "platform/notifier.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <print>

int main() {
    try {
        const auto app = mesharet::platform::createDesktopApp(mesharet::core::InteractionConfig{});
        const auto result = app->run();
        if (!result) {
            std::println(stderr, "Error: {}", result.error());
            const auto notifier = mesharet::platform::createGuiNotifier();
            if (const auto notifyResult = notifier->notify("mesharet - Error", result.error());
                !notifyResult) {
                std::println(stderr, "Notification error: {}", notifyResult.error());
            }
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
