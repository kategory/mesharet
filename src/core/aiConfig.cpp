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

#include "core/aiConfig.hpp"

#include "core/embeddedPrompts.hpp"
#include "core/userConfig.hpp"

#include <cctype>
#include <string>

namespace mesharet::core {

namespace {

constexpr std::string_view defaultTranscriptionModel = "voxtral-mini-transcribe-3-0";
constexpr std::string_view defaultFastRevisionModel = "mistral-small-2603";
constexpr std::string_view defaultEditorialRevisionModel = "mistral-large-4-0";

[[nodiscard]] std::vector<std::string> defaultBashContextBiasTerms() {
    return {
        "ls",      "cd",       "pwd",      "rm",        "cp",       "mv",       "mkdir",
        "rmdir",   "touch",    "cat",      "less",      "head",     "tail",     "grep",
        "find",    "chmod",    "chown",    "ln",        "tar",      "gzip",     "unzip",
        "curl",    "wget",     "ssh",      "scp",       "rsync",    "git",      "sudo",
        "echo",    "export",   "env",      "awk",       "sed",      "xargs",    "sort",
        "uniq",    "wc",       "cut",      "tr",        "tee",      "ps",       "kill",
        "top",     "df",       "du",       "which",     "man",      "PATH",     "HOME",
        "PWD",     "USER",     "-la",      "-al",       "-rf",      "-Rf",      "-i",
        "-r",      "-f",       "-v",       "--version", "--help",   ".cpp",     ".hpp",
        ".md",     ".txt",     ".sh",
    };
}

[[nodiscard]] ModeProfile makeBuiltInProfile(DictationMode mode, bool useRevisionLlm,
                                             ModelPair models, std::string_view prompt,
                                             std::vector<std::string> contextBiasTerms = {}) {
    return ModeProfile{
        .mode = mode,
        .id = std::string{dictationModeId(mode)},
        .key = std::string{dictationModeKey(mode)},
        .label = std::string{dictationModeLabel(mode)},
        .shortLabel = std::string{dictationModeShortLabel(mode)},
        .tooltip = std::string{dictationModeTooltip(mode)},
        .useRevisionLlm = useRevisionLlm,
        .passEnterThrough = modePassesEnterThroughByDefault(mode),
        .models = std::move(models),
        .language = {},
        .contextBiasTerms = std::move(contextBiasTerms),
        .systemPrompt = std::string{prompt},
    };
}

} // namespace

std::vector<ModeProfile> defaultModeProfiles() {
    return {
        makeBuiltInProfile(
            DictationMode::verbatim, false,
            ModelPair{
                .transcriptionModel = std::string{defaultTranscriptionModel},
                .revisionModel = {},
                .reasoningEffort = {},
            },
            {}),
        makeBuiltInProfile(
            DictationMode::copyEdit, true,
            ModelPair{
                .transcriptionModel = std::string{defaultTranscriptionModel},
                .revisionModel = std::string{defaultFastRevisionModel},
                .reasoningEffort = "none",
            },
            embeddedPrompts::copyEditSystemPrompt),
        makeBuiltInProfile(
            DictationMode::editorial, true,
            ModelPair{
                .transcriptionModel = std::string{defaultTranscriptionModel},
                .revisionModel = std::string{defaultEditorialRevisionModel},
                .reasoningEffort = "low",
            },
            embeddedPrompts::editorialSystemPrompt),
        makeBuiltInProfile(
            DictationMode::commandLine, true,
            ModelPair{
                .transcriptionModel = std::string{defaultTranscriptionModel},
                .revisionModel = std::string{defaultFastRevisionModel},
                .reasoningEffort = "none",
            },
            embeddedPrompts::commandLineSystemPrompt, defaultBashContextBiasTerms()),
    };
}

ModeProfile PipelineConfig::profileFor(DictationMode mode) const {
    for (const auto& profile : modes) {
        if (profile.mode == mode) {
            return profile;
        }
    }

    const auto defaults = defaultModeProfiles();
    for (const auto& profile : defaults) {
        if (profile.mode == mode) {
            return profile;
        }
    }
    return defaults.front();
}

std::optional<ModeProfile> PipelineConfig::profileById(std::string_view id) const {
    for (const auto& profile : modes) {
        if (profile.id == id) {
            return profile;
        }
    }
    if (const auto parsed = parseDictationModeId(id); parsed.has_value()) {
        return profileFor(*parsed);
    }
    return std::nullopt;
}

const std::vector<ModeProfile>& PipelineConfig::allProfiles() const noexcept {
    return modes;
}

std::string buildRevisionSystemPrompt(const ModeProfile& profile,
                                      std::string_view adHocContextPrompt) {
    if (!profile.useRevisionLlm) {
        return profile.systemPrompt;
    }

    std::size_t start = 0;
    while (start < adHocContextPrompt.size() &&
           std::isspace(static_cast<unsigned char>(adHocContextPrompt[start])) != 0) {
        ++start;
    }
    std::size_t end = adHocContextPrompt.size();
    while (end > start &&
           std::isspace(static_cast<unsigned char>(adHocContextPrompt[end - 1])) != 0) {
        --end;
    }
    const std::string_view trimmed = adHocContextPrompt.substr(start, end - start);
    if (trimmed.empty()) {
        return profile.systemPrompt;
    }

    std::string combined = profile.systemPrompt;
    combined.append("\n\nAdditional user-defined context and preferences for this session:\n"
                    "<user_context>\n");
    combined.append(trimmed);
    combined.append(
        "\n</user_context>\n\n"
        "Apply the domain knowledge, terminology, tone, and constraints from <user_context> to "
        "your output. However, NEVER violate the core output contract: output ONLY the final "
        "processed text (or the single raw shell command in Command Line mode) with no greetings, "
        "no explanations, no commentary, and no Markdown wrappers.");
    return combined;
}

ModeProfile defaultPromptifyProfile() {
    return ModeProfile{
        .mode = DictationMode::copyEdit,
        .id = "promptify",
        .key = {},
        .label = "Promptify",
        .shortLabel = "Promptify",
        .tooltip = {},
        .useRevisionLlm = true,
        .passEnterThrough = false,
        .models =
            ModelPair{
                .transcriptionModel = std::string{defaultTranscriptionModel},
                .revisionModel = std::string{defaultFastRevisionModel},
                .reasoningEffort = "none",
            },
        .language = {},
        .contextBiasTerms = {},
        .systemPrompt = std::string{embeddedPrompts::promptifySystemPrompt},
    };
}

std::string buildRevisionUserMessage(std::string_view rawTranscript) {
    std::string message;
    message.reserve(rawTranscript.size() + 26);
    message.append("<transcript>\n");
    message.append(rawTranscript);
    message.append("\n</transcript>");
    return message;
}

std::expected<std::string, std::string> resolveMistralApiKey() {
    const auto envKey = readEnvMistralApiKey();
    if (envKey.has_value()) {
        return *envKey;
    }

    const auto configPath = defaultConfigFilePath();
    if (!configPath) {
        return std::unexpected("MISTRAL_API_KEY environment variable is not set and " +
                               configPath.error());
    }

    return resolveMistralApiKeyFrom(std::nullopt, *configPath);
}

bool activeConfigRequiresApiKey(const PipelineConfig& config) noexcept {
    return config.api.requiresApiKey;
}

bool shouldPromptForConfiguration(ConfigPromptTrigger trigger, const PipelineConfig& aiConfig) {
    const bool requiresKey = activeConfigRequiresApiKey(aiConfig);
    if (!requiresKey) {
        return false;
    }

    const bool hasKey = resolveMistralApiKey().has_value();
    bool deferred = false;
    if (const auto loaded = loadUserConfig(); loaded) {
        deferred = loaded->apiKeyPromptDeferred;
    }
    return shouldPromptForApiKey(trigger, requiresKey, hasKey, deferred);
}

} // namespace mesharet::core
