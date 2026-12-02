#pragma once

#include "platform/notifier.hpp"

namespace mesharet::platform {

class LinuxNotifier final : public INotifier {
public:
    [[nodiscard]] std::expected<void, std::string> notify(std::string_view title,
                                                          std::string_view message) const override;
};

} // namespace mesharet::platform
