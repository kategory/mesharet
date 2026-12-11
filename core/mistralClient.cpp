#include "core/mistralClient.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace mesharet::core {

namespace {

[[nodiscard]] std::string trimWhitespace(std::string_view text) {
    std::size_t start = 0;
    while (start < text.size() &&
           std::isspace(static_cast<unsigned char>(text[start])) != 0) {
        ++start;
    }

    std::size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }

    return std::string{text.substr(start, end - start)};
}

[[nodiscard]] std::string formatApiError(int statusCode, std::string_view body) {
    std::string detail;
    if (!body.empty()) {
        try {
            const auto parsed = nlohmann::json::parse(body);
            if (parsed.contains("message") && parsed["message"].is_string()) {
                detail = parsed["message"].get<std::string>();
            } else if (parsed.contains("detail") && parsed["detail"].is_string()) {
                detail = parsed["detail"].get<std::string>();
            } else if (parsed.contains("error") && parsed["error"].is_object() &&
                       parsed["error"].contains("message") &&
                       parsed["error"]["message"].is_string()) {
                detail = parsed["error"]["message"].get<std::string>();
            }
        } catch (...) {
            // Fall back to truncated raw body below.
        }
    }

    if (detail.empty()) {
        constexpr std::size_t maxRawLength = 220;
        detail = std::string{body.substr(0, std::min(body.size(), maxRawLength))};
    }

    return "Mistral API HTTP " + std::to_string(statusCode) +
           (detail.empty() ? std::string{} : (": " + detail));
}

[[nodiscard]] std::expected<std::string, std::string>
extractChatMessageText(const nlohmann::json& responseJson) {
    if (!responseJson.contains("choices") || !responseJson["choices"].is_array() ||
        responseJson["choices"].empty()) {
        return std::unexpected(std::string{"Mistral chat response contained no choices."});
    }

    const auto& message = responseJson["choices"][0].value("message", nlohmann::json{});
    if (!message.contains("content")) {
        return std::unexpected(std::string{"Mistral chat response missing message.content."});
    }

    const auto& content = message["content"];
    if (content.is_string()) {
        return trimWhitespace(content.get<std::string>());
    }

    if (content.is_array()) {
        std::string combined;
        for (const auto& part : content) {
            if (!part.is_object()) {
                continue;
            }
            const std::string type = part.value("type", std::string{});
            if (type == "text" && part.contains("text") && part["text"].is_string()) {
                if (!combined.empty()) {
                    combined.push_back('\n');
                }
                combined.append(part["text"].get<std::string>());
            }
        }
        return trimWhitespace(combined);
    }

    return std::unexpected(std::string{"Unsupported message.content format in Mistral response."});
}

} // namespace

MistralClient::MistralClient(IHttpClient& httpClient, std::string apiKey, PipelineConfig config)
    : client(httpClient), mistralApiKey(std::move(apiKey)), pipelineConfig(std::move(config)) {}

const PipelineConfig& MistralClient::config() const noexcept {
    return pipelineConfig;
}

void MistralClient::setAdHocContextPrompt(std::string prompt) {
    pipelineConfig.adHocContextPrompt = std::move(prompt);
}

std::string MistralClient::endpointUrl(std::string_view path) const {
    std::string url = pipelineConfig.models.apiBaseUrl;
    while (!url.empty() && url.back() == '/') {
        url.pop_back();
    }
    url.append(path);
    return url;
}

std::expected<std::string, std::string>
MistralClient::transcribeAudioWav(std::span<const std::byte> wavBytes, const ModeProfile& profile,
                                  const std::vector<std::string>& contextBiasTerms) {
    if (wavBytes.empty()) {
        return std::unexpected(std::string{"Audio WAV payload is empty."});
    }

    std::vector<MultipartField> fields;
    fields.push_back(MultipartField{.name = "model", .value = profile.transcriptionModel});
    if (!contextBiasTerms.empty()) {
        std::string joinedBias;
        for (std::size_t index = 0; index < contextBiasTerms.size(); ++index) {
            if (index > 0) {
                joinedBias.push_back(',');
            }
            joinedBias.append(contextBiasTerms[index]);
        }
        fields.push_back(MultipartField{.name = "context_bias", .value = std::move(joinedBias)});
    }

    const auto response = client.postMultipart(
        endpointUrl("/v1/audio/transcriptions"), mistralApiKey, fields, "file", "dictation.wav",
        "audio/wav", wavBytes, pipelineConfig.models.requestTimeoutMs);
    if (!response) {
        return std::unexpected(response.error());
    }

    if (response->statusCode < 200 || response->statusCode >= 300) {
        return std::unexpected(formatApiError(response->statusCode, response->body));
    }

    try {
        const auto parsed = nlohmann::json::parse(response->body);
        if (!parsed.contains("text") || !parsed["text"].is_string()) {
            return std::unexpected(
                std::string{"Mistral transcription response missing string field 'text'."});
        }
        return trimWhitespace(parsed["text"].get<std::string>());
    } catch (const std::exception& error) {
        return std::unexpected(std::string{"Failed to parse Mistral transcription JSON: "} +
                               error.what());
    }
}

std::expected<std::string, std::string>
MistralClient::reviseTranscript(std::string_view rawTranscript, const ModeProfile& profile,
                                std::string_view adHocContextPrompt) {
    const std::string trimmedInput = trimWhitespace(rawTranscript);
    if (trimmedInput.empty()) {
        return std::string{};
    }

    const std::string systemPrompt = buildRevisionSystemPrompt(profile, adHocContextPrompt);
    const std::string userMessage = buildRevisionUserMessage(trimmedInput);

    nlohmann::json payload = {
        {"model", profile.revisionModel},
        {"messages",
         nlohmann::json::array({
             {{"role", "system"}, {"content", systemPrompt}},
             {{"role", "user"}, {"content", userMessage}},
         })},
    };
    if (!profile.reasoningEffort.empty()) {
        payload["reasoning_effort"] = profile.reasoningEffort;
    }

    const auto response = client.postJson(endpointUrl("/v1/chat/completions"), mistralApiKey,
                                          payload.dump(), pipelineConfig.models.requestTimeoutMs);
    if (!response) {
        return std::unexpected(response.error());
    }

    if (response->statusCode < 200 || response->statusCode >= 300) {
        return std::unexpected(formatApiError(response->statusCode, response->body));
    }

    try {
        const auto parsed = nlohmann::json::parse(response->body);
        return extractChatMessageText(parsed);
    } catch (const std::exception& error) {
        return std::unexpected(std::string{"Failed to parse Mistral chat JSON: "} + error.what());
    }
}

std::expected<DictationResult, std::string>
MistralClient::processUtterance(std::span<const std::byte> wavBytes, DictationMode mode) {
    const ModeProfile profile = pipelineConfig.profileFor(mode);

    const auto sttStart = std::chrono::steady_clock::now();
    const auto transcript =
        transcribeAudioWav(wavBytes, profile, pipelineConfig.contextBiasTerms);
    const auto sttEnd = std::chrono::steady_clock::now();
    if (!transcript) {
        return std::unexpected(transcript.error());
    }

    DictationResult result{
        .rawTranscript = *transcript,
        .finalText = *transcript,
        .usedRevisionLlm = false,
        .transcriptionMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(sttEnd - sttStart).count(),
        .revisionMs = 0,
    };

    if (!profile.useRevisionLlm || result.rawTranscript.empty()) {
        return result;
    }

    const auto llmStart = std::chrono::steady_clock::now();
    const auto revised =
        reviseTranscript(result.rawTranscript, profile, pipelineConfig.adHocContextPrompt);
    const auto llmEnd = std::chrono::steady_clock::now();
    if (!revised) {
        return std::unexpected(revised.error());
    }

    result.finalText = *revised;
    result.usedRevisionLlm = true;
    result.revisionMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(llmEnd - llmStart).count();
    return result;
}

} // namespace mesharet::core
