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
    processUtterance(std::span<const std::byte> wavBytes, const ModeProfile& profile);

    [[nodiscard]] std::expected<DictationResult, std::string>
    processUtterance(std::span<const std::byte> wavBytes, DictationMode mode);

    // Transcribes a spoken context instruction and distills it via the Promptify LLM into a
    // concise, reusable Prompt Amendment.
    [[nodiscard]] std::expected<std::string, std::string>
    promptifyTranscript(std::string_view rawTranscript);

    [[nodiscard]] std::expected<std::string, std::string>
    processPromptAmendment(std::span<const std::byte> wavBytes);

private:
    IHttpClient& client;
    std::string mistralApiKey;
    PipelineConfig pipelineConfig;

    [[nodiscard]] std::string endpointUrl(std::string_view path) const;
};

} // namespace mesharet::core
