// Copyright (C) 2026 Jörg Kunze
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

#include "core/mistralClient.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace mesharet::core {

namespace {

[[nodiscard]] std::string trimWhitespace(std::string_view text) {
    std::size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start])) != 0) {
        ++start;
    }

    std::size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }

    return std::string{text.substr(start, end - start)};
}

[[nodiscard]] std::string normalizeLanguageHint(std::string_view raw) {
    std::string trimmed = trimWhitespace(raw);
    for (char& ch : trimmed) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (trimmed.empty() || trimmed == "auto") {
        return {};
    }
    return trimmed;
}

[[nodiscard]] std::vector<std::string>
mergeContextBiasTerms(const std::vector<std::string>& modeTerms,
                      const std::vector<std::string>& globalTerms) {
    constexpr std::size_t maxVoxtralContextBiasTerms = 100;
    std::vector<std::string> merged;
    merged.reserve(std::min(maxVoxtralContextBiasTerms, modeTerms.size() + globalTerms.size()));

    auto appendUnique = [&merged](const std::vector<std::string>& source) {
        for (const std::string& rawTerm : source) {
            if (merged.size() >= maxVoxtralContextBiasTerms) {
                return;
            }
            std::string term = trimWhitespace(rawTerm);
            if (term.empty()) {
                continue;
            }
            if (std::find(merged.begin(), merged.end(), term) == merged.end()) {
                merged.push_back(std::move(term));
            }
        }
    };

    appendUnique(modeTerms);
    appendUnique(globalTerms);
    return merged;
}

[[nodiscard]] bool isTransientHttpStatus(int statusCode) noexcept {
    return statusCode == 429 || statusCode == 500 || statusCode == 502 || statusCode == 503 ||
           statusCode == 504;
}

template <typename RequestFn>
[[nodiscard]] std::expected<HttpResponse, std::string>
executeWithTransientRetry(RequestFn&& requestFn, int maxRetries, int baseDelayMs) {
    const int attempts = std::max(0, maxRetries) + 1;
    std::expected<HttpResponse, std::string> lastResponse =
        std::unexpected(std::string{"HTTP request was not executed."});

    for (int attempt = 0; attempt < attempts; ++attempt) {
        lastResponse = requestFn();
        const bool shouldRetry =
            (attempt + 1 < attempts) &&
            (lastResponse.has_value() && isTransientHttpStatus(lastResponse->statusCode));
        if (!shouldRetry) {
            return lastResponse;
        }

        if (baseDelayMs > 0) {
            const int delayMs = baseDelayMs * (attempt + 1);
            std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
        }
    }

    return lastResponse;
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
    std::string url = pipelineConfig.api.apiBaseUrl;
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
    fields.push_back(MultipartField{.name = "model", .value = profile.models.transcriptionModel});

    const std::string modeLanguage = normalizeLanguageHint(profile.language);
    const std::string effectiveLanguage =
        !modeLanguage.empty() ? modeLanguage
                              : normalizeLanguageHint(pipelineConfig.transcriptionLanguage);
    if (!effectiveLanguage.empty()) {
        fields.push_back(MultipartField{.name = "language", .value = effectiveLanguage});
    }

    // Voxtral's /v1/audio/transcriptions API expects each context_bias term as a separate
    // repeated multipart form field (up to 100 terms).
    const std::vector<std::string> mergedBiasTerms =
        mergeContextBiasTerms(profile.contextBiasTerms, contextBiasTerms);
    for (const std::string& term : mergedBiasTerms) {
        fields.push_back(MultipartField{.name = "context_bias", .value = term});
    }

    const std::string url = endpointUrl("/v1/audio/transcriptions");
    const auto response = executeWithTransientRetry(
        [&]() {
            return client.postMultipart(url, mistralApiKey, fields, "file", "dictation.wav",
                                        "audio/wav", wavBytes, pipelineConfig.api.requestTimeoutMs);
        },
        pipelineConfig.api.maxTransientRetries, pipelineConfig.api.transientRetryDelayMs);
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
        {"model", profile.models.revisionModel},
        {"messages", nlohmann::json::array({
                         {{"role", "system"}, {"content", systemPrompt}},
                         {{"role", "user"}, {"content", userMessage}},
                     })},
    };
    if (!profile.models.reasoningEffort.empty()) {
        payload["reasoning_effort"] = profile.models.reasoningEffort;
    }

    const std::string url = endpointUrl("/v1/chat/completions");
    const std::string jsonBody = payload.dump();
    const auto response = executeWithTransientRetry(
        [&]() {
            return client.postJson(url, mistralApiKey, jsonBody,
                                   pipelineConfig.api.requestTimeoutMs);
        },
        pipelineConfig.api.maxTransientRetries, pipelineConfig.api.transientRetryDelayMs);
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
MistralClient::processUtterance(std::span<const std::byte> wavBytes, const ModeProfile& profile) {
    const auto sttStart = std::chrono::steady_clock::now();
    const auto transcript = transcribeAudioWav(wavBytes, profile, pipelineConfig.contextBiasTerms);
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

    if (!profile.useRevisionLlm || profile.models.revisionModel.empty() ||
        result.rawTranscript.empty()) {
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

std::expected<DictationResult, std::string>
MistralClient::processUtterance(std::span<const std::byte> wavBytes, DictationMode mode) {
    return processUtterance(wavBytes, pipelineConfig.profileFor(mode));
}

std::expected<std::string, std::string>
MistralClient::promptifyTranscript(std::string_view rawTranscript) {
    const std::string trimmedInput = trimWhitespace(rawTranscript);
    if (trimmedInput.empty()) {
        return std::string{};
    }

    const ModeProfile promptifyProfile = defaultPromptifyProfile();
    nlohmann::json payload = {
        {"model", promptifyProfile.models.revisionModel},
        {"messages", nlohmann::json::array({
                         {{"role", "system"}, {"content", promptifyProfile.systemPrompt}},
                         {{"role", "user"}, {"content", trimmedInput}},
                     })},
    };
    if (!promptifyProfile.models.reasoningEffort.empty()) {
        payload["reasoning_effort"] = promptifyProfile.models.reasoningEffort;
    }

    const std::string url = endpointUrl("/v1/chat/completions");
    const std::string jsonBody = payload.dump();
    const auto response = executeWithTransientRetry(
        [&]() {
            return client.postJson(url, mistralApiKey, jsonBody,
                                   pipelineConfig.api.requestTimeoutMs);
        },
        pipelineConfig.api.maxTransientRetries, pipelineConfig.api.transientRetryDelayMs);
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

std::expected<std::string, std::string>
MistralClient::processPromptAmendment(std::span<const std::byte> wavBytes) {
    const ModeProfile promptifyProfile = defaultPromptifyProfile();
    const auto transcript =
        transcribeAudioWav(wavBytes, promptifyProfile, pipelineConfig.contextBiasTerms);
    if (!transcript) {
        return std::unexpected(transcript.error());
    }
    const std::string trimmedTranscript = trimWhitespace(*transcript);
    if (trimmedTranscript.empty()) {
        return std::unexpected(std::string{"No speech was recognized in the prompt recording."});
    }
    return promptifyTranscript(trimmedTranscript);
}

} // namespace mesharet::core
