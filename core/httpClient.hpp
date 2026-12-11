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
