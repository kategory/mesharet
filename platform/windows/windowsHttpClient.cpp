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

#include "platform/windows/windowsHttpClient.hpp"

#include "platform/httpClientFactory.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <winhttp.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::platform {

namespace {

class WinHttpHandle {
public:
    explicit WinHttpHandle(HINTERNET rawHandle = nullptr) noexcept : handle(rawHandle) {}
    ~WinHttpHandle() {
        if (handle != nullptr) {
            WinHttpCloseHandle(handle);
        }
    }

    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;

    [[nodiscard]] HINTERNET get() const noexcept {
        return handle;
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return handle != nullptr;
    }

private:
    HINTERNET handle{nullptr};
};

[[nodiscard]] std::wstring utf8ToWide(std::string_view input) {
    if (input.empty()) {
        return {};
    }

    const int requiredSize =
        MultiByteToWideChar(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), nullptr, 0);
    if (requiredSize <= 0) {
        return {};
    }

    std::wstring output(static_cast<std::size_t>(requiredSize), L'\0');
    const int written = MultiByteToWideChar(
        CP_UTF8, 0, input.data(), static_cast<int>(input.size()), output.data(), requiredSize);
    if (written <= 0) {
        return {};
    }
    return output;
}

[[nodiscard]] std::string formatWin32Error(std::string_view context, DWORD errorCode) {
    return std::string{context} + " (WinHTTP error " + std::to_string(errorCode) + ")";
}

void appendStringBytes(std::vector<std::byte>& buffer, std::string_view text) {
    if (text.empty()) {
        return;
    }
    const std::size_t oldSize = buffer.size();
    buffer.resize(oldSize + text.size());
    std::memcpy(buffer.data() + oldSize, text.data(), text.size());
}

[[nodiscard]] std::expected<core::HttpResponse, std::string>
executeWinHttpPost(std::string_view url, std::string_view bearerToken,
                   std::string_view contentTypeHeader, std::span<const std::byte> bodyBytes,
                   int timeoutMs) {
    const std::wstring wideUrl = utf8ToWide(url);
    if (wideUrl.empty()) {
        return std::unexpected(std::string{"Invalid URL passed to WindowsHttpClient."});
    }

    URL_COMPONENTS urlComponents{};
    urlComponents.dwStructSize = sizeof(urlComponents);
    urlComponents.dwSchemeLength = static_cast<DWORD>(-1);
    urlComponents.dwHostNameLength = static_cast<DWORD>(-1);
    urlComponents.dwUrlPathLength = static_cast<DWORD>(-1);
    urlComponents.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (WinHttpCrackUrl(wideUrl.c_str(), static_cast<DWORD>(wideUrl.size()), 0, &urlComponents) ==
        FALSE) {
        return std::unexpected(formatWin32Error("Failed to parse HTTPS URL", GetLastError()));
    }

    const std::wstring hostName(urlComponents.lpszHostName, urlComponents.dwHostNameLength);
    std::wstring pathAndQuery;
    if (urlComponents.dwUrlPathLength > 0) {
        pathAndQuery.assign(urlComponents.lpszUrlPath, urlComponents.dwUrlPathLength);
    } else {
        pathAndQuery = L"/";
    }
    if (urlComponents.dwExtraInfoLength > 0) {
        pathAndQuery.append(urlComponents.lpszExtraInfo, urlComponents.dwExtraInfoLength);
    }

    WinHttpHandle session(WinHttpOpen(L"mesharet/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        return std::unexpected(
            formatWin32Error("Failed to open WinHTTP session", GetLastError()));
    }

    WinHttpSetTimeouts(session.get(), timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    WinHttpHandle connection(
        WinHttpConnect(session.get(), hostName.c_str(), urlComponents.nPort, 0));
    if (!connection) {
        return std::unexpected(formatWin32Error("Failed to connect to host", GetLastError()));
    }

    const DWORD requestFlags =
        (urlComponents.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request(WinHttpOpenRequest(connection.get(), L"POST", pathAndQuery.c_str(),
                                             nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, requestFlags));
    if (!request) {
        return std::unexpected(
            formatWin32Error("Failed to open WinHTTP POST request", GetLastError()));
    }

    std::string headersUtf8 = "Content-Type: ";
    headersUtf8.append(contentTypeHeader);
    headersUtf8.append("\r\nAccept: application/json\r\n");
    if (!bearerToken.empty()) {
        headersUtf8.append("Authorization: Bearer ");
        headersUtf8.append(bearerToken);
        headersUtf8.append("\r\n");
    }

    const std::wstring wideHeaders = utf8ToWide(headersUtf8);
    const DWORD bodyLength = static_cast<DWORD>(bodyBytes.size());
    void* bodyPtr =
        bodyBytes.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<std::byte*>(bodyBytes.data());

    if (WinHttpSendRequest(request.get(), wideHeaders.c_str(),
                           static_cast<DWORD>(wideHeaders.size()), bodyPtr, bodyLength, bodyLength,
                           0) == FALSE) {
        return std::unexpected(formatWin32Error("Failed to send HTTPS request", GetLastError()));
    }

    if (WinHttpReceiveResponse(request.get(), nullptr) == FALSE) {
        return std::unexpected(
            formatWin32Error("Failed to receive HTTPS response", GetLastError()));
    }

    DWORD statusCode = 0;
    DWORD statusCodeSize = sizeof(statusCode);
    if (WinHttpQueryHeaders(request.get(),
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusCodeSize,
                            WINHTTP_NO_HEADER_INDEX) == FALSE) {
        return std::unexpected(
            formatWin32Error("Failed to query HTTP status code", GetLastError()));
    }

    std::string responseBody;
    for (;;) {
        DWORD availableBytes = 0;
        if (WinHttpQueryDataAvailable(request.get(), &availableBytes) == FALSE) {
            return std::unexpected(
                formatWin32Error("Failed to query HTTP response size", GetLastError()));
        }
        if (availableBytes == 0) {
            break;
        }

        const std::size_t currentSize = responseBody.size();
        responseBody.resize(currentSize + availableBytes);
        DWORD bytesRead = 0;
        if (WinHttpReadData(request.get(), responseBody.data() + currentSize, availableBytes,
                            &bytesRead) == FALSE) {
            return std::unexpected(
                formatWin32Error("Failed to read HTTP response body", GetLastError()));
        }
        responseBody.resize(currentSize + bytesRead);
    }

    return core::HttpResponse{
        .statusCode = static_cast<int>(statusCode),
        .body = std::move(responseBody),
    };
}

} // namespace

std::expected<core::HttpResponse, std::string>
WindowsHttpClient::postJson(std::string_view url, std::string_view bearerToken,
                            std::string_view jsonBody, int timeoutMs) {
    const auto bodySpan =
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(jsonBody.data()),
                                   jsonBody.size());
    return executeWinHttpPost(url, bearerToken, "application/json", bodySpan, timeoutMs);
}

std::expected<core::HttpResponse, std::string> WindowsHttpClient::postMultipart(
    std::string_view url, std::string_view bearerToken,
    std::span<const core::MultipartField> textFields, std::string_view fileFieldName,
    std::string_view fileName, std::string_view fileMimeType, std::span<const std::byte> fileBytes,
    int timeoutMs) {
    constexpr std::string_view boundary = "----KategoryMesharetMultipartBoundary9a4f2c";

    std::vector<std::byte> body;
    body.reserve(fileBytes.size() + 512U);

    for (const auto& field : textFields) {
        appendStringBytes(body, "--");
        appendStringBytes(body, boundary);
        appendStringBytes(body, "\r\nContent-Disposition: form-data; name=\"");
        appendStringBytes(body, field.name);
        appendStringBytes(body, "\"\r\n\r\n");
        appendStringBytes(body, field.value);
        appendStringBytes(body, "\r\n");
    }

    appendStringBytes(body, "--");
    appendStringBytes(body, boundary);
    appendStringBytes(body, "\r\nContent-Disposition: form-data; name=\"");
    appendStringBytes(body, fileFieldName);
    appendStringBytes(body, "\"; filename=\"");
    appendStringBytes(body, fileName);
    appendStringBytes(body, "\"\r\nContent-Type: ");
    appendStringBytes(body, fileMimeType);
    appendStringBytes(body, "\r\n\r\n");

    if (!fileBytes.empty()) {
        const std::size_t oldSize = body.size();
        body.resize(oldSize + fileBytes.size());
        std::memcpy(body.data() + oldSize, fileBytes.data(), fileBytes.size());
    }

    appendStringBytes(body, "\r\n--");
    appendStringBytes(body, boundary);
    appendStringBytes(body, "--\r\n");

    std::string contentType = "multipart/form-data; boundary=";
    contentType.append(boundary);

    return executeWinHttpPost(url, bearerToken, contentType, body, timeoutMs);
}

std::unique_ptr<core::IHttpClient> createHttpClient() {
    return std::make_unique<WindowsHttpClient>();
}

} // namespace mesharet::platform
