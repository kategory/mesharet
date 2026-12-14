#include "platform/linux/linuxDesktopApp.hpp"

#include "core/greeting.hpp"
#include "platform/notifier.hpp"

#include <memory>

namespace mesharet::platform {

LinuxDesktopApp::LinuxDesktopApp(core::InteractionConfig config)
    : interactionConfig(config) {}

std::expected<void, std::string> LinuxDesktopApp::run() {
    const auto greeting = core::getGreeting();
    if (!greeting) {
        return std::unexpected(greeting.error());
    }

    const auto notifier = createGuiNotifier();
    const std::string message =
        *greeting +
        "\n\n(Linux Wayland/X11 tray & key-capture adapter pending; initial mode: '" +
        std::string{core::dictationModeLabel(interactionConfig.initialMode)} + "')";
    return notifier->notify("mesharet", message);
}

std::unique_ptr<IDesktopApp> createDesktopApp(core::InteractionConfig config) {
    return std::make_unique<LinuxDesktopApp>(config);
}

} // namespace mesharet::platform
