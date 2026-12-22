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

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace mesharet::core {

struct UserConfig {
    std::string mistralApiKey;
    // Optional ISO 639-1 language hint for Voxtral STT (e.g., "en", "de"), or "auto"/empty for
    // automatic language detection.
    std::string transcriptionLanguage;
    // Set to true when the user chooses "Later" on the startup setup prompt so autostart does not
    // nag on every login. Re-prompts automatically when the user attempts to dictate.
    bool apiKeyPromptDeferred{false};
    // Optional persistent voice-recorded or manually edited session context prompt embedded into
    // Copy Edit (C), Editorial (E), and Command Line (T) system prompts.
    std::string promptAmendment;
};

enum class ConfigPromptTrigger {
    startup,
    usageAttempt,
};

[[nodiscard]] bool shouldPromptForApiKey(ConfigPromptTrigger trigger, bool modelRequiresApiKey,
                                         bool hasResolvedApiKey,
                                         bool apiKeyPromptDeferred) noexcept;

[[nodiscard]] std::expected<std::filesystem::path, std::string> defaultConfigFilePath();

[[nodiscard]] std::expected<UserConfig, std::string>
loadUserConfigFromFile(const std::filesystem::path& filePath);

[[nodiscard]] std::expected<UserConfig, std::string> loadUserConfig();

[[nodiscard]] std::expected<void, std::string>
saveUserConfigToFile(const std::filesystem::path& filePath, const UserConfig& config);

[[nodiscard]] std::expected<void, std::string> saveUserConfig(const UserConfig& config);

[[nodiscard]] std::expected<void, std::string> saveApiKeyPromptDeferred(bool deferred);

[[nodiscard]] std::expected<void, std::string>
savePromptAmendmentToFile(const std::filesystem::path& filePath, std::string_view amendment);

[[nodiscard]] std::expected<void, std::string> savePromptAmendment(std::string_view amendment);

[[nodiscard]] std::optional<std::string> readEnvMistralApiKey();

[[nodiscard]] std::expected<std::string, std::string>
resolveMistralApiKeyFrom(std::optional<std::string_view> envApiKey,
                         const std::filesystem::path& configFilePath);

} // namespace mesharet::core
