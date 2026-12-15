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

#include "core/httpClient.hpp"

namespace mesharet::platform {

class WindowsHttpClient final : public core::IHttpClient {
public:
    WindowsHttpClient() = default;
    ~WindowsHttpClient() override = default;

    [[nodiscard]] std::expected<core::HttpResponse, std::string>
    postJson(std::string_view url, std::string_view bearerToken, std::string_view jsonBody,
             int timeoutMs) override;

    [[nodiscard]] std::expected<core::HttpResponse, std::string>
    postMultipart(std::string_view url, std::string_view bearerToken,
                  std::span<const core::MultipartField> textFields, std::string_view fileFieldName,
                  std::string_view fileName, std::string_view fileMimeType,
                  std::span<const std::byte> fileBytes, int timeoutMs) override;
};

} // namespace mesharet::platform
