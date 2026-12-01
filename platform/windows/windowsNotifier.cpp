#include "platform/windows/windowsNotifier.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace mesharet::platform {

namespace {

[[nodiscard]] std::expected<std::wstring, std::string> utf8ToWide(std::string_view input) {
    if (input.empty()) {
        return std::wstring{};
    }

    const int requiredSize = MultiByteToWideChar(
        CP_UTF8,
        0,
        input.data(),
        static_cast<int>(input.size()),
        nullptr,
        0
    );
    if (requiredSize <= 0) {
        return std::unexpected(std::string{"Failed to compute UTF-16 buffer size."});
    }

    std::wstring result(static_cast<std::size_t>(requiredSize), L'\0');
    const int written = MultiByteToWideChar(
        CP_UTF8,
        0,
        input.data(),
        static_cast<int>(input.size()),
        result.data(),
        requiredSize
    );
    if (written <= 0) {
        return std::unexpected(std::string{"Failed to convert UTF-8 string to UTF-16."});
    }

    return result;
}

} // namespace

std::expected<void, std::string> WindowsNotifier::notify(
    std::string_view title,
    std::string_view message
) const {
    const auto wideTitle = utf8ToWide(title);
    if (!wideTitle) {
        return std::unexpected(wideTitle.error());
    }

    const auto wideMessage = utf8ToWide(message);
    if (!wideMessage) {
        return std::unexpected(wideMessage.error());
    }

    const int response = MessageBoxW(
        nullptr,
        wideMessage->c_str(),
        wideTitle->c_str(),
        MB_OK | MB_ICONINFORMATION
    );
    if (response == 0) {
        return std::unexpected(std::string{"Win32 MessageBoxW failed."});
    }

    return {};
}

std::unique_ptr<INotifier> createGuiNotifier() {
    return std::make_unique<WindowsNotifier>();
}

} // namespace mesharet::platform
