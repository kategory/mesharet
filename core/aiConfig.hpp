#pragma once

#include "core/interactionModel.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::core {

// Central model identifiers and API defaults.
// Future versions will allow overriding these defaults per user and per mode from config.json.
struct ModelDefaults {
    std::string transcriptionModel{"voxtral-mini-transcribe-3-0"};
    std::string revisionModel{"mistral-small-2603"};
    std::string apiBaseUrl{"https://api.mistral.ai"};
    std::string revisionReasoningEffort{"none"};
    int requestTimeoutMs{45000};
    int maxTransientRetries{2};
    int transientRetryDelayMs{350};
};

struct ModeProfile {
    DictationMode mode{DictationMode::proofread};
    std::string id;
    std::string label;
    std::string shortLabel;
    bool useRevisionLlm{false};
    bool passEnterThrough{true};
    std::string transcriptionModel;
    std::string revisionModel;
    std::string reasoningEffort;
    std::string systemPrompt;
};

struct PipelineConfig {
    ModelDefaults models{};
    // Reserved for future ad-hoc spoken session context (e.g., domain/topic hints).
    std::string adHocContextPrompt{};
    // Reserved for future Voxtral context_bias vocabulary terms.
    std::vector<std::string> contextBiasTerms{};

    [[nodiscard]] ModeProfile profileFor(DictationMode mode) const;
};

[[nodiscard]] std::string buildRevisionSystemPrompt(const ModeProfile& profile,
                                                    std::string_view adHocContextPrompt);
[[nodiscard]] std::string buildRevisionUserMessage(std::string_view rawTranscript);
[[nodiscard]] std::expected<std::string, std::string> resolveMistralApiKey();

} // namespace mesharet::core
