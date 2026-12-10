#pragma once

#include "core/interactionModel.hpp"

#include <expected>
#include <memory>
#include <string>

namespace mesharet::platform {

class IDesktopApp {
public:
    virtual ~IDesktopApp() = default;

    [[nodiscard]] virtual std::expected<void, std::string> run() = 0;
};

[[nodiscard]] std::unique_ptr<IDesktopApp> createDesktopApp(core::InteractionConfig config = {});

} // namespace mesharet::platform
