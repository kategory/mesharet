#pragma once

#include "core/aiConfig.hpp"
#include "core/httpClient.hpp"
#include "core/interactionModel.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::core {

struct DictationResult {
    std::string rawTranscript;
    std::string finalText;
    bool usedRevisionLlm{false};
    std::int64_t transcriptionMs{0};
    std::int64_t revisionMs{0};
};

class MistralClient {
public:
    MistralClient(IHttpClient& httpClient, std::string apiKey, PipelineConfig config = {});

    [[nodiscard]] const PipelineConfig& config() const noexcept;
    void setAdHocContextPrompt(std::string prompt);

    [[nodiscard]] std::expected<std::string, std::string>
    transcribeAudioWav(std::span<const std::byte> wavBytes, const ModeProfile& profile,
                       const std::vector<std::string>& contextBiasTerms = {});

    [[nodiscard]] std::expected<std::string, std::string>
    reviseTranscript(std::string_view rawTranscript, const ModeProfile& profile,
                     std::string_view adHocContextPrompt = {});

    [[nodiscard]] std::expected<DictationResult, std::string>
    processUtterance(std::span<const std::byte> wavBytes, DictationMode mode);

private:
    IHttpClient& client;
    std::string mistralApiKey;
    PipelineConfig pipelineConfig;

    [[nodiscard]] std::string endpointUrl(std::string_view path) const;
};

} // namespace mesharet::core
