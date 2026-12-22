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
#include "core/modelCatalog.hpp"
#include "core/userConfig.hpp"

#include <cctype>
#include <format>
#include <stdexcept>
#include <string>

namespace mesharet::core {

namespace {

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

ModelPair makeModelPairFromCatalog(std::string_view transcriptionCatalogId,
                                   std::string_view revisionCatalogId) {
    const auto stt = resolveCatalogModel(transcriptionCatalogId);
    if (!stt) {
        throw std::logic_error(stt.error());
    }

    ModelPair pair{
        .transcriptionCatalogId = stt->id,
        .transcriptionModel = stt->providerModelId,
        .revisionCatalogId = {},
        .revisionModel = {},
        .reasoningEffort = {},
    };

    if (!revisionCatalogId.empty()) {
        const auto llm = resolveCatalogModel(revisionCatalogId);
        if (!llm) {
            throw std::logic_error(llm.error());
        }
        pair.revisionCatalogId = llm->id;
        pair.revisionModel = llm->providerModelId;
        pair.reasoningEffort = llm->reasoningEffort;
    }

    return pair;
}

std::vector<ModeProfile> defaultModeProfiles() {
    return {
        makeBuiltInProfile(DictationMode::verbatim, false,
                           makeModelPairFromCatalog(catalogModelIds::standardTranscription), {}),
        makeBuiltInProfile(DictationMode::copyEdit, true,
                           makeModelPairFromCatalog(catalogModelIds::standardTranscription,
                                                    catalogModelIds::standardRevision),
                           embeddedPrompts::copyEditSystemPrompt),
        makeBuiltInProfile(DictationMode::editorial, true,
                           makeModelPairFromCatalog(catalogModelIds::standardTranscription,
                                                    catalogModelIds::editorialRevision),
                           embeddedPrompts::editorialSystemPrompt),
        makeBuiltInProfile(DictationMode::commandLine, true,
                           makeModelPairFromCatalog(catalogModelIds::standardTranscription,
                                                    catalogModelIds::standardRevision),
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
        .models = makeModelPairFromCatalog(catalogModelIds::standardTranscription,
                                           catalogModelIds::standardRevision),
        .language = {},
        .contextBiasTerms = {},
        .systemPrompt = std::string{embeddedPrompts::promptifySystemPrompt},
    };
}

std::string formatModelsDocumentationMarkdown() {
    std::string md;
    md.reserve(4096);
    md.append(
        "<!--\n"
        "    Copyright (C) 2026 Jörg Kunze\n"
        "    SPDX-License-Identifier: GPL-3.0-or-later\n"
        "\n"
        "    This file is part of Mesharet.\n"
        "\n"
        "    Mesharet is free software: you can redistribute it and/or modify\n"
        "    it under the terms of the GNU General Public License as published by\n"
        "    the Free Software Foundation, either version 3 of the License, or\n"
        "    (at your option) any later version.\n"
        "\n"
        "    Mesharet is distributed in the hope that it will be useful,\n"
        "    but WITHOUT ANY WARRANTY; without even the implied warranty of\n"
        "    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the\n"
        "    GNU General Public License for more details.\n"
        "\n"
        "    You should have received a copy of the GNU General Public License\n"
        "    along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.\n"
        "-->\n"
        "\n"
        "<!--\n"
        "    AUTO-GENERATED FILE - DO NOT EDIT MANUALLY.\n"
        "    Source of truth: src/core/modelCatalog.cpp and src/core/aiConfig.cpp\n"
        "    Regenerate via: cmake --build --preset <preset> --target updateModelsDoc\n"
        "-->\n"
        "\n"
        "# Mesharet Built-In Model Catalog\n"
        "\n"
        "This reference is generated directly from Mesharet's built-in C++23 Model Catalog "
        "(`src/core/modelCatalog.cpp`) and mode registry (`src/core/aiConfig.cpp`). "
        "Run `mesharet-cli --models` at any time to inspect the active model assignments from the "
        "command line.\n"
        "\n"
        "## 1. Catalog Entries\n"
        "\n"
        "| Catalog ID | Role | Provider | Provider Model ID | Default `reasoning_effort` | "
        "Requires API Key | Description |\n"
        "| :--- | :--- | :--- | :--- | :--- | :--- | :--- |\n");

    for (const auto& entry : builtInModelCatalog()) {
        const std::string reasoningDisplay =
            entry.reasoningEffort.empty() ? "—" : std::format("`{}`", entry.reasoningEffort);
        const std::string apiKeyDisplay = entry.requiresApiKey ? "Yes" : "No";
        md.append(std::format("| `{}` | {} | {} | `{}` | {} | {} | {} |\n", entry.id,
                              modelRoleLabel(entry.role), entry.provider, entry.providerModelId,
                              reasoningDisplay, apiKeyDisplay, entry.description));
    }

    md.append(
        "\n"
        "## 2. Built-In Mode Assignments\n"
        "\n"
        "| Mode | Key | Transcription (`STT`) | Revision (`LLM`) | `reasoning_effort` | "
        "`Enter` Behavior |\n"
        "| :--- | :--- | :--- | :--- | :--- | :--- |\n");

    const auto appendModeRow = [&md](const ModeProfile& profile, std::string_view enterBehavior) {
        const std::string keyDisplay =
            profile.key.empty() ? "—" : std::format("`{}`", profile.key);
        const std::string sttDisplay = std::format("`{}` (`{}`)",
                                                   profile.models.transcriptionCatalogId,
                                                   profile.models.transcriptionModel);
        const std::string llmDisplay =
            profile.useRevisionLlm
                ? std::format("`{}` (`{}`)", profile.models.revisionCatalogId,
                              profile.models.revisionModel)
                : "*(none — STT only)*";
        const std::string reasoningDisplay =
            (profile.useRevisionLlm && !profile.models.reasoningEffort.empty())
                ? std::format("`{}`", profile.models.reasoningEffort)
                : "—";
        md.append(std::format("| **{}** | {} | {} | {} | {} | {} |\n", profile.label, keyDisplay,
                              sttDisplay, llmDisplay, reasoningDisplay, enterBehavior));
    };

    for (const auto& profile : defaultModeProfiles()) {
        const std::string_view enterBehavior =
            profile.passEnterThrough ? "Passes `Enter` through" : "Held back (review before run)";
        appendModeRow(profile, enterBehavior);
    }
    appendModeRow(defaultPromptifyProfile(), "Internal (`Ctx` prompt distillation)");

    md.append(
        "\n"
        "---\n"
        "\n"
        "*Back to the [Mesharet User Manual](manual.md).*\n");

    return md;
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
