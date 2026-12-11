#pragma once

#include "core/httpClient.hpp"

#include <memory>

namespace mesharet::platform {

[[nodiscard]] std::unique_ptr<core::IHttpClient> createHttpClient();

} // namespace mesharet::platform
