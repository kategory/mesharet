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

#include "platform/httpClientFactory.hpp"

#include <curl/curl.h>

#include <array>
#include <cstddef>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>

namespace mesharet::platform {

namespace {

void ensureCurlInitialized() {
    static std::once_flag initFlag;
    std::call_once(initFlag, []() { (void)curl_global_init(CURL_GLOBAL_DEFAULT); });
}

struct CurlEasyDeleter {
    void operator()(CURL* handle) const noexcept {
        if (handle != nullptr) {
            curl_easy_cleanup(handle);
        }
    }
};

struct CurlSlistDeleter {
    void operator()(curl_slist* list) const noexcept {
        if (list != nullptr) {
            curl_slist_free_all(list);
        }
    }
};

struct CurlMimeDeleter {
    void operator()(curl_mime* mime) const noexcept {
        if (mime != nullptr) {
            curl_mime_free(mime);
        }
    }
};

using CurlEasyPtr = std::unique_ptr<CURL, CurlEasyDeleter>;
using CurlSlistPtr = std::unique_ptr<curl_slist, CurlSlistDeleter>;
using CurlMimePtr = std::unique_ptr<curl_mime, CurlMimeDeleter>;

std::size_t writeBodyCallback(char* data, std::size_t size, std::size_t count, void* userData) {
    const std::size_t totalBytes = size * count;
    if (userData == nullptr || totalBytes == 0) {
        return totalBytes;
    }

    auto* output = static_cast<std::string*>(userData);
    try {
        output->append(data, totalBytes);
        return totalBytes;
    } catch (...) {
        return 0;
    }
}

[[nodiscard]] std::expected<core::HttpResponse, std::string>
performRequest(CURL* curl, curl_slist* headers, std::string_view url, int timeoutMs) {
    std::string responseBody;
    std::array<char, CURL_ERROR_SIZE> errorBuffer{};

    const std::string urlString{url};
    curl_easy_setopt(curl, CURLOPT_URL, urlString.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &writeBodyCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBody);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorBuffer.data());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "mesharet/0.1.0");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    const long clampedTimeoutMs = (timeoutMs > 0) ? static_cast<long>(timeoutMs) : 45000L;
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, clampedTimeoutMs);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS,
                     (clampedTimeoutMs < 15000L) ? clampedTimeoutMs : 15000L);

    const CURLcode result = curl_easy_perform(curl);
    if (result != CURLE_OK) {
        const std::string detail = (errorBuffer[0] != '\0')
                                       ? std::string{errorBuffer.data()}
                                       : std::string{curl_easy_strerror(result)};
        return std::unexpected(std::string{"HTTPS request failed: "} + detail);
    }

    long statusCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);

    return core::HttpResponse{
        .statusCode = static_cast<int>(statusCode),
        .body = std::move(responseBody),
    };
}

class LinuxCurlHttpClient final : public core::IHttpClient {
public:
    LinuxCurlHttpClient() {
        ensureCurlInitialized();
    }

    [[nodiscard]] std::expected<core::HttpResponse, std::string>
    postJson(std::string_view url, std::string_view bearerToken, std::string_view jsonBody,
             int timeoutMs) override {
        CurlEasyPtr curl(curl_easy_init());
        if (!curl) {
            return std::unexpected(std::string{"Failed to initialize libcurl handle."});
        }

        const std::string authHeader = "Authorization: Bearer " + std::string{bearerToken};
        curl_slist* rawHeaders = nullptr;
        rawHeaders = curl_slist_append(rawHeaders, authHeader.c_str());
        rawHeaders = curl_slist_append(rawHeaders, "Content-Type: application/json");
        rawHeaders = curl_slist_append(rawHeaders, "Accept: application/json");
        CurlSlistPtr headers(rawHeaders);
        if (!headers) {
            return std::unexpected(std::string{"Failed to construct HTTP headers."});
        }

        const std::string bodyCopy{jsonBody};
        curl_easy_setopt(curl.get(), CURLOPT_POST, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, bodyCopy.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE_LARGE,
                         static_cast<curl_off_t>(bodyCopy.size()));

        return performRequest(curl.get(), headers.get(), url, timeoutMs);
    }

    [[nodiscard]] std::expected<core::HttpResponse, std::string>
    postMultipart(std::string_view url, std::string_view bearerToken,
                  std::span<const core::MultipartField> textFields, std::string_view fileFieldName,
                  std::string_view fileName, std::string_view fileMimeType,
                  std::span<const std::byte> fileBytes, int timeoutMs) override {
        CurlEasyPtr curl(curl_easy_init());
        if (!curl) {
            return std::unexpected(std::string{"Failed to initialize libcurl handle."});
        }

        const std::string authHeader = "Authorization: Bearer " + std::string{bearerToken};
        curl_slist* rawHeaders = nullptr;
        rawHeaders = curl_slist_append(rawHeaders, authHeader.c_str());
        rawHeaders = curl_slist_append(rawHeaders, "Accept: application/json");
        CurlSlistPtr headers(rawHeaders);
        if (!headers) {
            return std::unexpected(std::string{"Failed to construct HTTP headers."});
        }

        CurlMimePtr mime(curl_mime_init(curl.get()));
        if (!mime) {
            return std::unexpected(std::string{"Failed to initialize libcurl multipart body."});
        }

        for (const auto& field : textFields) {
            curl_mimepart* part = curl_mime_addpart(mime.get());
            if (part == nullptr || curl_mime_name(part, field.name.c_str()) != CURLE_OK ||
                curl_mime_data(part, field.value.data(), field.value.size()) != CURLE_OK) {
                return std::unexpected(
                    std::string{"Failed to append multipart text field to HTTPS request."});
            }
        }

        curl_mimepart* filePart = curl_mime_addpart(mime.get());
        const std::string fileFieldStr{fileFieldName};
        const std::string fileNameStr{fileName};
        const std::string fileMimeStr{fileMimeType};
        if (filePart == nullptr || curl_mime_name(filePart, fileFieldStr.c_str()) != CURLE_OK ||
            curl_mime_filename(filePart, fileNameStr.c_str()) != CURLE_OK ||
            curl_mime_type(filePart, fileMimeStr.c_str()) != CURLE_OK ||
            curl_mime_data(filePart, reinterpret_cast<const char*>(fileBytes.data()),
                           fileBytes.size()) != CURLE_OK) {
            return std::unexpected(
                std::string{"Failed to append multipart audio payload to HTTPS request."});
        }

        curl_easy_setopt(curl.get(), CURLOPT_MIMEPOST, mime.get());
        return performRequest(curl.get(), headers.get(), url, timeoutMs);
    }
};

} // namespace

std::unique_ptr<core::IHttpClient> createHttpClient() {
    return std::make_unique<LinuxCurlHttpClient>();
}

} // namespace mesharet::platform
