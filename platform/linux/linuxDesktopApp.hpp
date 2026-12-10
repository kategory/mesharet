#pragma once

#include "core/interactionModel.hpp"
#include "platform/desktopApp.hpp"

#include <expected>
#include <string>

namespace mesharet::platform {

class LinuxDesktopApp final : public IDesktopApp {
public:
    explicit LinuxDesktopApp(core::InteractionConfig config);

    [[nodiscard]] std::expected<void, std::string> run() override;

private:
    core::InteractionConfig interactionConfig;
};

} // namespace mesharet::platform
