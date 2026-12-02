#include "platform/consoleNotifier.hpp"

#include <print>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mesharet::platform {

std::expected<void, std::string> ConsoleNotifier::notify(std::string_view /*title*/,
                                                         std::string_view message) const {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::println("{}", message);
    return {};
}

std::unique_ptr<INotifier> createConsoleNotifier() {
    return std::make_unique<ConsoleNotifier>();
}

} // namespace mesharet::platform
