#pragma once

#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace mesharet::platform {

class INotifier {
public:
    virtual ~INotifier() = default;

    [[nodiscard]] virtual std::expected<void, std::string> notify(
        std::string_view title,
        std::string_view message
    ) const = 0;
};

[[nodiscard]] std::unique_ptr<INotifier> createConsoleNotifier();
[[nodiscard]] std::unique_ptr<INotifier> createGuiNotifier();

} // namespace mesharet::platform
