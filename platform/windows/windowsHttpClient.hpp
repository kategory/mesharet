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
