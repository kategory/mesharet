// SPDX-FileCopyrightText: 2026 Jörg Kunze
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Mesharet.
//
// Mesharet is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Mesharet is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::core {

struct HttpResponse {
    int statusCode{0};
    std::string body;
};

struct MultipartField {
    std::string name;
    std::string value;
};

// Platform-independent HTTPS client contract implemented by OS-native adapters in platform/.
class IHttpClient {
public:
    virtual ~IHttpClient() = default;

    [[nodiscard]] virtual std::expected<HttpResponse, std::string>
    postJson(std::string_view url, std::string_view bearerToken, std::string_view jsonBody,
             int timeoutMs) = 0;

    [[nodiscard]] virtual std::expected<HttpResponse, std::string>
    postMultipart(std::string_view url, std::string_view bearerToken,
                  std::span<const MultipartField> textFields, std::string_view fileFieldName,
                  std::string_view fileName, std::string_view fileMimeType,
                  std::span<const std::byte> fileBytes, int timeoutMs) = 0;
};

} // namespace mesharet::core
