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

#pragma once

#include "core/interactionModel.hpp"
#include "core/modelCatalog.hpp"
#include "core/userConfig.hpp"

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::core {

// Each dictation mode always pairs an audio transcription model with an optional revision LLM.
// Catalog IDs reference entries in builtInModelCatalog(); resolved provider strings are populated
// from the catalog so modes never hardcode provider model identifiers.
struct ModelPair {
    std::string transcriptionCatalogId{};
    std::string transcriptionModel{};
    std::string revisionCatalogId{};
    std::string revisionModel{};
    std::string reasoningEffort{};
};

[[nodiscard]] ModelPair makeModelPairFromCatalog(std::string_view transcriptionCatalogId,
                                                 std::string_view revisionCatalogId = {});

struct ApiSettings {
    std::string apiBaseUrl{"https://api.mistral.ai"};
    // Future local/self-hosted model endpoints can set this to false so no API key is required.
    bool requiresApiKey{true};
    int requestTimeoutMs{45000};
    int maxTransientRetries{2};
    int transientRetryDelayMs{350};
};

struct ModeProfile {
    DictationMode mode{DictationMode::copyEdit};
    std::string id;
    std::string key;
    std::string label;
    std::string shortLabel;
    std::string tooltip;
    bool useRevisionLlm{false};
    bool passEnterThrough{true};
    ModelPair models{};
    // Optional per-mode ISO 639-1 language override (empty or "auto" inherits global setting).
    std::string language{};
    // Per-mode Voxtral context_bias vocabulary terms (up to 100 combined with global terms).
    std::vector<std::string> contextBiasTerms{};
    std::string systemPrompt;
};

[[nodiscard]] std::vector<ModeProfile> defaultModeProfiles();

struct PipelineConfig {
    ApiSettings api{};
    // Data-driven mode registry: built-in defaults today, extensible with user-defined custom
    // modes and per-mode overrides from config.json / user Markdown prompt files later.
    std::vector<ModeProfile> modes{defaultModeProfiles()};
    // Global STT language hint ("auto" or empty = automatic detection; e.g., "en", "de").
    std::string transcriptionLanguage{"auto"};
    // Reserved for future ad-hoc spoken session context (e.g., domain/topic hints).
    std::string adHocContextPrompt{};
    // Additional global Voxtral context_bias vocabulary terms.
    std::vector<std::string> contextBiasTerms{};

    [[nodiscard]] ModeProfile profileFor(DictationMode mode) const;
    [[nodiscard]] std::optional<ModeProfile> profileById(std::string_view id) const;
    [[nodiscard]] const std::vector<ModeProfile>& allProfiles() const noexcept;
};

[[nodiscard]] std::string buildRevisionSystemPrompt(const ModeProfile& profile,
                                                    std::string_view adHocContextPrompt);
[[nodiscard]] std::string buildRevisionUserMessage(std::string_view rawTranscript);
[[nodiscard]] ModeProfile defaultPromptifyProfile();
[[nodiscard]] std::string formatModelsDocumentationMarkdown();
[[nodiscard]] std::expected<std::string, std::string> resolveMistralApiKey();
[[nodiscard]] bool activeConfigRequiresApiKey(const PipelineConfig& config) noexcept;
[[nodiscard]] bool shouldPromptForConfiguration(ConfigPromptTrigger trigger,
                                                const PipelineConfig& aiConfig);

} // namespace mesharet::core
