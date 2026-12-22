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

#include "core/userConfig.hpp"

#include <nlohmann/json.hpp>

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mesharet::core {

namespace {

[[nodiscard]] std::optional<std::string> readEnvVar(const char* name) {
#if defined(_WIN32)
    char* rawValue = nullptr;
    std::size_t rawLength = 0;
    if (_dupenv_s(&rawValue, &rawLength, name) != 0 || rawValue == nullptr) {
        return std::nullopt;
    }
    std::string value(rawValue);
    std::free(rawValue);
    if (value.empty()) {
        return std::nullopt;
    }
    return value;
#else
    const char* rawValue = std::getenv(name);
    if (rawValue == nullptr || rawValue[0] == '\0') {
        return std::nullopt;
    }
    return std::string(rawValue);
#endif
}

[[nodiscard]] std::string trimWhitespace(std::string_view input) {
    std::size_t start = 0;
    while (start < input.size() &&
           std::isspace(static_cast<unsigned char>(input[start])) != 0) {
        ++start;
    }

    std::size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1])) != 0) {
        --end;
    }

    return std::string(input.substr(start, end - start));
}

} // namespace

bool shouldPromptForApiKey(ConfigPromptTrigger trigger, bool modelRequiresApiKey,
                           bool hasResolvedApiKey, bool apiKeyPromptDeferred) noexcept {
    if (!modelRequiresApiKey || hasResolvedApiKey) {
        return false;
    }
    return (trigger == ConfigPromptTrigger::usageAttempt) || !apiKeyPromptDeferred;
}

std::expected<std::filesystem::path, std::string> defaultConfigFilePath() {
#if defined(_WIN32)
    const auto appData = readEnvVar("APPDATA");
    if (!appData) {
        return std::unexpected(
            std::string{"APPDATA environment variable is not set; cannot locate config.json."});
    }
    return std::filesystem::path(*appData) / "mesharet" / "config.json";
#else
    if (const auto xdgConfigHome = readEnvVar("XDG_CONFIG_HOME"); xdgConfigHome) {
        return std::filesystem::path(*xdgConfigHome) / "mesharet" / "config.json";
    }
    const auto home = readEnvVar("HOME");
    if (!home) {
        return std::unexpected(std::string{
            "Neither XDG_CONFIG_HOME nor HOME environment variable is set; cannot locate "
            "config.json."});
    }
    return std::filesystem::path(*home) / ".config" / "mesharet" / "config.json";
#endif
}

std::expected<UserConfig, std::string>
loadUserConfigFromFile(const std::filesystem::path& filePath) {
    std::error_code ec;
    if (!std::filesystem::exists(filePath, ec)) {
        if (ec) {
            return std::unexpected("Failed to access configuration file '" + filePath.string() +
                                   "': " + ec.message());
        }
        return UserConfig{};
    }

    std::ifstream input(filePath, std::ios::binary);
    if (!input) {
        return std::unexpected("Failed to open configuration file '" + filePath.string() + "'.");
    }

    nlohmann::json parsed;
    try {
        input >> parsed;
    } catch (const nlohmann::json::exception& error) {
        return std::unexpected("Failed to parse JSON configuration file '" + filePath.string() +
                               "': " + error.what());
    }

    if (!parsed.is_object()) {
        return std::unexpected("Configuration file '" + filePath.string() +
                               "' must contain a top-level JSON object.");
    }

    UserConfig config;
    if (const auto it = parsed.find("mistralApiKey"); it != parsed.end()) {
        if (!it->is_string()) {
            return std::unexpected("Configuration field 'mistralApiKey' in '" + filePath.string() +
                                   "' must be a string.");
        }
        config.mistralApiKey = trimWhitespace(it->get<std::string>());
    }
    if (const auto it = parsed.find("transcriptionLanguage"); it != parsed.end()) {
        if (!it->is_string()) {
            return std::unexpected("Configuration field 'transcriptionLanguage' in '" +
                                   filePath.string() + "' must be a string.");
        }
        config.transcriptionLanguage = trimWhitespace(it->get<std::string>());
    }
    if (const auto it = parsed.find("apiKeyPromptDeferred"); it != parsed.end()) {
        if (!it->is_boolean()) {
            return std::unexpected("Configuration field 'apiKeyPromptDeferred' in '" +
                                   filePath.string() + "' must be a boolean.");
        }
        config.apiKeyPromptDeferred = it->get<bool>();
    }
    if (const auto it = parsed.find("promptAmendment"); it != parsed.end()) {
        if (!it->is_string()) {
            return std::unexpected("Configuration field 'promptAmendment' in '" +
                                   filePath.string() + "' must be a string.");
        }
        config.promptAmendment = trimWhitespace(it->get<std::string>());
    }

    return config;
}

std::expected<UserConfig, std::string> loadUserConfig() {
    const auto filePath = defaultConfigFilePath();
    if (!filePath) {
        return std::unexpected(filePath.error());
    }
    return loadUserConfigFromFile(*filePath);
}

std::expected<void, std::string>
saveUserConfigToFile(const std::filesystem::path& filePath, const UserConfig& config) {
    const std::filesystem::path parentDir = filePath.parent_path();
    if (!parentDir.empty()) {
        std::error_code ec;
        const bool existedBefore = std::filesystem::exists(parentDir, ec);
        ec.clear();
        std::filesystem::create_directories(parentDir, ec);
        if (ec) {
            return std::unexpected("Failed to create configuration directory '" +
                                   parentDir.string() + "': " + ec.message());
        }
#if !defined(_WIN32)
        if (!existedBefore) {
            (void)::chmod(parentDir.c_str(), 0700);
        }
#else
        (void)existedBefore;
#endif
    }

    nlohmann::json root = nlohmann::json::object();
    std::error_code existsEc;
    if (std::filesystem::exists(filePath, existsEc) && !existsEc) {
        std::ifstream existingInput(filePath, std::ios::binary);
        if (existingInput) {
            try {
                nlohmann::json existing;
                existingInput >> existing;
                if (existing.is_object()) {
                    root = std::move(existing);
                }
            } catch (const nlohmann::json::exception&) {
                // Overwrite corrupt file only when explicitly saving new configuration.
                root = nlohmann::json::object();
            }
        }
    }

    const std::string trimmedApiKey = trimWhitespace(config.mistralApiKey);
    root["mistralApiKey"] = trimmedApiKey;
    const std::string trimmedLanguage = trimWhitespace(config.transcriptionLanguage);
    if (!trimmedLanguage.empty()) {
        root["transcriptionLanguage"] = trimmedLanguage;
    }
    // Clear deferral once a key is provided; otherwise persist the caller's deferral choice.
    if (!trimmedApiKey.empty()) {
        root["apiKeyPromptDeferred"] = false;
    } else if (config.apiKeyPromptDeferred) {
        root["apiKeyPromptDeferred"] = true;
    } else {
        root.erase("apiKeyPromptDeferred");
    }
    const std::string trimmedAmendment = trimWhitespace(config.promptAmendment);
    if (!trimmedAmendment.empty()) {
        root["promptAmendment"] = trimmedAmendment;
    }
    const std::string serialized = root.dump(4) + "\n";

#if !defined(_WIN32)
    const int fd = ::open(filePath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return std::unexpected("Failed to open configuration file '" + filePath.string() +
                               "' for writing: " + std::strerror(errno));
    }
    if (::fchmod(fd, 0600) != 0) {
        const int savedErrno = errno;
        ::close(fd);
        return std::unexpected("Failed to set 0600 permissions on configuration file '" +
                               filePath.string() + "': " + std::strerror(savedErrno));
    }

    std::size_t totalWritten = 0;
    while (totalWritten < serialized.size()) {
        const ssize_t written =
            ::write(fd, serialized.data() + totalWritten, serialized.size() - totalWritten);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            const int savedErrno = errno;
            ::close(fd);
            return std::unexpected("Failed to write configuration file '" + filePath.string() +
                                   "': " + std::strerror(savedErrno));
        }
        totalWritten += static_cast<std::size_t>(written);
    }

    if (::close(fd) != 0) {
        return std::unexpected("Failed to close configuration file '" + filePath.string() +
                               "': " + std::strerror(errno));
    }
#else
    std::ofstream output(filePath, std::ios::binary | std::ios::trunc);
    if (!output) {
        return std::unexpected("Failed to open configuration file '" + filePath.string() +
                               "' for writing.");
    }
    output.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
    output.flush();
    if (!output) {
        return std::unexpected("Failed to write configuration file '" + filePath.string() + "'.");
    }
#endif

    return {};
}

std::expected<void, std::string> saveUserConfig(const UserConfig& config) {
    const auto filePath = defaultConfigFilePath();
    if (!filePath) {
        return std::unexpected(filePath.error());
    }
    return saveUserConfigToFile(*filePath, config);
}

std::expected<void, std::string> saveApiKeyPromptDeferred(bool deferred) {
    const auto filePath = defaultConfigFilePath();
    if (!filePath) {
        return std::unexpected(filePath.error());
    }
    UserConfig config;
    if (const auto loaded = loadUserConfigFromFile(*filePath); loaded) {
        config = *loaded;
    }
    config.apiKeyPromptDeferred = deferred;
    return saveUserConfigToFile(*filePath, config);
}

std::expected<void, std::string>
savePromptAmendmentToFile(const std::filesystem::path& filePath, std::string_view amendment) {
    const std::filesystem::path parentDir = filePath.parent_path();
    if (!parentDir.empty()) {
        std::error_code ec;
        const bool existedBefore = std::filesystem::exists(parentDir, ec);
        ec.clear();
        std::filesystem::create_directories(parentDir, ec);
        if (ec) {
            return std::unexpected("Failed to create configuration directory '" +
                                   parentDir.string() + "': " + ec.message());
        }
#if !defined(_WIN32)
        if (!existedBefore) {
            (void)::chmod(parentDir.c_str(), 0700);
        }
#else
        (void)existedBefore;
#endif
    }

    nlohmann::json root = nlohmann::json::object();
    std::error_code existsEc;
    if (std::filesystem::exists(filePath, existsEc) && !existsEc) {
        std::ifstream existingInput(filePath, std::ios::binary);
        if (existingInput) {
            try {
                nlohmann::json existing;
                existingInput >> existing;
                if (existing.is_object()) {
                    root = std::move(existing);
                }
            } catch (const nlohmann::json::exception&) {
                root = nlohmann::json::object();
            }
        }
    }

    const std::string trimmed = trimWhitespace(amendment);
    if (trimmed.empty()) {
        root.erase("promptAmendment");
    } else {
        root["promptAmendment"] = trimmed;
    }

    const std::string serialized = root.dump(4) + "\n";

#if !defined(_WIN32)
    const int fd = ::open(filePath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return std::unexpected("Failed to open configuration file '" + filePath.string() +
                               "' for writing: " + std::strerror(errno));
    }
    if (::fchmod(fd, 0600) != 0) {
        const int savedErrno = errno;
        ::close(fd);
        return std::unexpected("Failed to set 0600 permissions on configuration file '" +
                               filePath.string() + "': " + std::strerror(savedErrno));
    }
    std::size_t totalWritten = 0;
    while (totalWritten < serialized.size()) {
        const ssize_t written =
            ::write(fd, serialized.data() + totalWritten, serialized.size() - totalWritten);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            const int savedErrno = errno;
            ::close(fd);
            return std::unexpected("Failed to write configuration file '" + filePath.string() +
                                   "': " + std::strerror(savedErrno));
        }
        totalWritten += static_cast<std::size_t>(written);
    }
    if (::close(fd) != 0) {
        return std::unexpected("Failed to close configuration file '" + filePath.string() +
                               "': " + std::strerror(errno));
    }
#else
    std::ofstream output(filePath, std::ios::binary | std::ios::trunc);
    if (!output) {
        return std::unexpected("Failed to open configuration file '" + filePath.string() +
                               "' for writing.");
    }
    output.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
    output.flush();
    if (!output) {
        return std::unexpected("Failed to write configuration file '" + filePath.string() + "'.");
    }
#endif
    return {};
}

std::expected<void, std::string> savePromptAmendment(std::string_view amendment) {
    const auto filePath = defaultConfigFilePath();
    if (!filePath) {
        return std::unexpected(filePath.error());
    }
    return savePromptAmendmentToFile(*filePath, amendment);
}

std::optional<std::string> readEnvMistralApiKey() {
    const auto raw = readEnvVar("MISTRAL_API_KEY");
    if (!raw) {
        return std::nullopt;
    }
    const std::string trimmed = trimWhitespace(*raw);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    return trimmed;
}

std::expected<std::string, std::string>
resolveMistralApiKeyFrom(std::optional<std::string_view> envApiKey,
                         const std::filesystem::path& configFilePath) {
    // Precedence: MISTRAL_API_KEY environment variable overrides config.json so users can
    // temporarily override their saved key from a shell session.
    if (envApiKey.has_value()) {
        const std::string trimmedEnv = trimWhitespace(*envApiKey);
        if (!trimmedEnv.empty()) {
            return trimmedEnv;
        }
    }

    const auto userConfig = loadUserConfigFromFile(configFilePath);
    if (!userConfig) {
        return std::unexpected(userConfig.error());
    }

    if (!userConfig->mistralApiKey.empty()) {
        return userConfig->mistralApiKey;
    }

    return std::unexpected(
        "Mistral API key is not configured. Enter your key via the tray Configuration dialog (" +
        configFilePath.string() + ") or set the MISTRAL_API_KEY environment variable.");
}

} // namespace mesharet::core
