#include "core/greeting.hpp"

namespace mesharet::core {

std::expected<std::string, std::string> getGreeting() {
    return std::string{"Hello World from mesharet (C++23 Core)!"};
}

} // namespace mesharet::core
