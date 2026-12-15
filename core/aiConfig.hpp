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
