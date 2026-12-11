#include "platform/httpClientFactory.hpp"

#include <memory>
#include <string>

namespace mesharet::platform {

namespace {

class LinuxStubHttpClient final : public core::IHttpClient {
public:
    [[nodiscard]] std::expected<core::HttpResponse, std::string>
    postJson(std::string_view /*url*/, std::string_view /*bearerToken*/,
             std::string_view /*jsonBody*/, int /*timeoutMs*/) override {
        return std::unexpected(
            std::string{"Linux HTTPS client adapter is not implemented yet (planned via libcurl)."});
    }

    [[nodiscard]] std::expected<core::HttpResponse, std::string>
    postMultipart(std::string_view /*url*/, std::string_view /*bearerToken*/,
                  std::span<const core::MultipartField> /*textFields*/,
                  std::string_view /*fileFieldName*/, std::string_view /*fileName*/,
                  std::string_view /*fileMimeType*/, std::span<const std::byte> /*fileBytes*/,
                  int /*timeoutMs*/) override {
        return std::unexpected(
            std::string{"Linux HTTPS client adapter is not implemented yet (planned via libcurl)."});
    }
};

} // namespace

std::unique_ptr<core::IHttpClient> createHttpClient() {
    return std::make_unique<LinuxStubHttpClient>();
}

} // namespace mesharet::platform
