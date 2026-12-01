#pragma once

#include <expected>
#include <string>

namespace mesharet::core {

[[nodiscard]] std::expected<std::string, std::string> getGreeting();

} // namespace mesharet::core
