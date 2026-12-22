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
#include "core/greeting.hpp"
#include "core/interactionModel.hpp"
#include "core/licenseInfo.hpp"
#include "core/mistralClient.hpp"
#include "core/modelCatalog.hpp"
#include "core/userConfig.hpp"
#include "core/wavEncoder.hpp"
#include "platform/audioCapture.hpp"
#include "platform/httpClientFactory.hpp"
#include "platform/notifier.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <print>
#include <string>
#include <string_view>
#include <vector>

namespace {

void printUsage() {
    const mesharet::core::PipelineConfig config;
    std::println("mesharet-cli - Cross-platform dictation CLI");
    std::println("");
    std::println("Usage:");
    std::println("  mesharet-cli                                   Print greeting");
    std::println("  mesharet-cli --version                         Show version and license notice");
    std::println("  mesharet-cli --models                          Show model catalog and per-mode pairs");
    std::println("  mesharet-cli --export-models-md                Print generated docs/models.md to stdout");
    std::println("  mesharet-cli --write-models-md <path>          Update models.md only if changed");
    std::println("  mesharet-cli --check-models-md <path>          Verify models.md is up to date");
    std::println("  mesharet-cli --record [--mode <mode>] [--language <auto|en|de|...>]");
    std::println("  mesharet-cli --transcribe <file.wav> [--mode <mode>] [--language <code>]");
    std::println("  mesharet-cli --test-llm <text> [--mode <mode>] Test revision LLM on text");
    std::println("");
    std::println("Modes: verbatim | copyedit (default) | editorial | terminal");
    for (const auto& profile : config.allProfiles()) {
        if (profile.useRevisionLlm) {
            std::println("  [{}] {:13} STT={}, LLM={} (reasoning_effort={})", profile.key,
                         profile.label, profile.models.transcriptionModel,
                         profile.models.revisionModel, profile.models.reasoningEffort);
        } else {
            std::println("  [{}] {:13} STT={}, LLM=none", profile.key, profile.label,
                         profile.models.transcriptionModel);
        }
    }
}

[[nodiscard]] mesharet::core::DictationMode parseModeArg(std::string_view value) {
    if (const auto parsed = mesharet::core::parseDictationModeId(value); parsed.has_value()) {
        return *parsed;
    }
    return mesharet::core::DictationMode::copyEdit;
}

[[nodiscard]] std::expected<std::vector<std::byte>, std::string>
readBinaryFile(const std::string& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        return std::unexpected(std::string{"Failed to open file: "} + path);
    }

    const std::streamsize size = input.tellg();
    if (size <= 0) {
        return std::unexpected(std::string{"File is empty: "} + path);
    }
    input.seekg(0, std::ios::beg);

    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(bytes.data()), size)) {
        return std::unexpected(std::string{"Failed to read file: "} + path);
    }
    return bytes;
}

[[nodiscard]] std::string normalizeLineEndingsToLf(std::string_view text) {
    std::string normalized;
    normalized.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
            continue;
        }
        normalized.push_back(text[i]);
    }
    return normalized;
}

[[nodiscard]] std::optional<std::string> readTextFileBinary(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return std::nullopt;
    }
    std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return normalizeLineEndingsToLf(content);
}

[[nodiscard]] int runWriteModelsMd(const std::filesystem::path& outputPath) {
    const std::string generated = mesharet::core::formatModelsDocumentationMarkdown();
    if (const auto existing = readTextFileBinary(outputPath);
        existing.has_value() && *existing == generated) {
        std::println("Already up to date: {}", outputPath.string());
        return EXIT_SUCCESS;
    }

    if (outputPath.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(outputPath.parent_path(), ec);
    }

    std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
    if (!output) {
        std::println(stderr, "Error: Failed to open '{}' for writing.", outputPath.string());
        return EXIT_FAILURE;
    }
    output.write(generated.data(), static_cast<std::streamsize>(generated.size()));
    if (!output) {
        std::println(stderr, "Error: Failed to write '{}'.", outputPath.string());
        return EXIT_FAILURE;
    }
    std::println("Updated: {}", outputPath.string());
    return EXIT_SUCCESS;
}

[[nodiscard]] int runCheckModelsMd(const std::filesystem::path& filePath) {
    const std::string expected = mesharet::core::formatModelsDocumentationMarkdown();
    const auto existing = readTextFileBinary(filePath);
    if (!existing.has_value()) {
        std::println(stderr,
                     "FAIL: '{}' does not exist. Run: cmake --build --preset <preset> --target "
                     "updateModelsDoc",
                     filePath.string());
        return EXIT_FAILURE;
    }
    if (*existing != expected) {
        std::println(stderr,
                     "FAIL: '{}' is out of date with src/core/modelCatalog.cpp / "
                     "src/core/aiConfig.cpp. Run: cmake --build --preset <preset> --target "
                     "updateModelsDoc",
                     filePath.string());
        return EXIT_FAILURE;
    }
    std::println("PASS: '{}' is up to date with the built-in model catalog.", filePath.string());
    return EXIT_SUCCESS;
}

[[nodiscard]] mesharet::core::PipelineConfig
buildCliPipelineConfig(std::string_view languageOverride) {
    mesharet::core::PipelineConfig config;
    if (!languageOverride.empty()) {
        config.transcriptionLanguage = std::string{languageOverride};
    } else if (const auto userCfg = mesharet::core::loadUserConfig();
               userCfg && !userCfg->transcriptionLanguage.empty()) {
        config.transcriptionLanguage = userCfg->transcriptionLanguage;
    }
    return config;
}

[[nodiscard]] int runRecordMode(mesharet::core::DictationMode mode,
                                std::string_view languageOverride) {
    const auto apiKey = mesharet::core::resolveMistralApiKey();
    if (!apiKey) {
        std::println(stderr, "Error: {}", apiKey.error());
        return EXIT_FAILURE;
    }

    std::mutex sampleMutex;
    std::vector<std::int16_t> samples;
    samples.reserve(mesharet::core::defaultAudioSampleRateHz * 10U);

    const auto capture = mesharet::platform::createAudioCapture(
        mesharet::core::defaultAudioSampleRateHz, mesharet::core::defaultAudioChannels);
    const auto startResult =
        capture->start([&sampleMutex, &samples](std::span<const std::int16_t> chunk) {
            std::scoped_lock lock(sampleMutex);
            samples.insert(samples.end(), chunk.begin(), chunk.end());
        });
    if (!startResult) {
        std::println(stderr, "Error: {}", startResult.error());
        return EXIT_FAILURE;
    }

    std::println("Recording microphone in RAM (mode: {}). Press Enter to stop...",
                 mesharet::core::dictationModeLabel(mode));
    std::string line;
    (void)std::getline(std::cin, line);
    capture->stop();

    std::vector<std::int16_t> recorded;
    {
        std::scoped_lock lock(sampleMutex);
        recorded = std::move(samples);
    }

    if (recorded.empty()) {
        std::println(stderr, "Error: No audio samples captured.");
        return EXIT_FAILURE;
    }

    const auto wavBytes = mesharet::core::encodePcm16ToWav(
        recorded, mesharet::core::defaultAudioSampleRateHz, mesharet::core::defaultAudioChannels);
    std::println("Captured {} samples ({} bytes WAV in RAM). Sending to Mistral...",
                 recorded.size(), wavBytes.size());

    const auto httpClient = mesharet::platform::createHttpClient();
    mesharet::core::MistralClient mistral(*httpClient, *apiKey,
                                          buildCliPipelineConfig(languageOverride));
    const auto result = mistral.processUtterance(wavBytes, mode);
    if (!result) {
        std::println(stderr, "Error: {}", result.error());
        return EXIT_FAILURE;
    }

    std::println("Raw ({} ms): {}", result->transcriptionMs, result->rawTranscript);
    if (result->usedRevisionLlm) {
        std::println("Final ({} ms): {}", result->revisionMs, result->finalText);
    }
    return EXIT_SUCCESS;
}

[[nodiscard]] int runTranscribeFileMode(const std::string& filePath,
                                        mesharet::core::DictationMode mode,
                                        std::string_view languageOverride) {
    const auto apiKey = mesharet::core::resolveMistralApiKey();
    if (!apiKey) {
        std::println(stderr, "Error: {}", apiKey.error());
        return EXIT_FAILURE;
    }

    const auto wavBytes = readBinaryFile(filePath);
    if (!wavBytes) {
        std::println(stderr, "Error: {}", wavBytes.error());
        return EXIT_FAILURE;
    }

    const auto httpClient = mesharet::platform::createHttpClient();
    mesharet::core::MistralClient mistral(*httpClient, *apiKey,
                                          buildCliPipelineConfig(languageOverride));
    const auto result = mistral.processUtterance(*wavBytes, mode);
    if (!result) {
        std::println(stderr, "Error: {}", result.error());
        return EXIT_FAILURE;
    }

    std::println("Raw ({} ms): {}", result->transcriptionMs, result->rawTranscript);
    if (result->usedRevisionLlm) {
        std::println("Final ({} ms): {}", result->revisionMs, result->finalText);
    }
    return EXIT_SUCCESS;
}

[[nodiscard]] int runTestLlmMode(std::string_view inputText, mesharet::core::DictationMode mode) {
    const auto apiKey = mesharet::core::resolveMistralApiKey();
    if (!apiKey) {
        std::println(stderr, "Error: {}", apiKey.error());
        return EXIT_FAILURE;
    }

    const auto httpClient = mesharet::platform::createHttpClient();
    mesharet::core::MistralClient mistral(*httpClient, *apiKey);
    const auto profile = mistral.config().profileFor(mode);
    if (!profile.useRevisionLlm) {
        std::println("{}", inputText);
        return EXIT_SUCCESS;
    }
    const auto revised = mistral.reviseTranscript(inputText, profile);
    if (!revised) {
        std::println(stderr, "Error: {}", revised.error());
        return EXIT_FAILURE;
    }

    std::println("{}", *revised);
    return EXIT_SUCCESS;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const auto notifier = mesharet::platform::createConsoleNotifier();

        if (argc <= 1) {
            const auto greeting = mesharet::core::getGreeting();
            if (!greeting) {
                std::println(stderr, "Error: {}", greeting.error());
                return EXIT_FAILURE;
            }
            const auto result = notifier->notify("mesharet", *greeting);
            if (!result) {
                std::println(stderr, "Error: {}", result.error());
                return EXIT_FAILURE;
            }
            return EXIT_SUCCESS;
        }

        mesharet::core::DictationMode mode = mesharet::core::DictationMode::copyEdit;
        std::string languageOverride;
        std::string command;
        std::string commandArg;

        for (int index = 1; index < argc; ++index) {
            const std::string_view arg(argv[index]);
            if (arg == "--help" || arg == "-h") {
                printUsage();
                return EXIT_SUCCESS;
            }
            if (arg == "--version" || arg == "-v") {
                std::println("{}", mesharet::core::formatCliVersionNotice("mesharet-cli"));
                return EXIT_SUCCESS;
            }
            if (arg == "--models") {
                const mesharet::core::PipelineConfig config;
                std::println("API base URL: {}", config.api.apiBaseUrl);
                std::println("");
                std::println("Built-in model catalog:");
                for (const auto& entry : mesharet::core::builtInModelCatalog()) {
                    if (!entry.reasoningEffort.empty()) {
                        std::println("  {:22} [{}] {} -> {} (reasoning_effort={})", entry.id,
                                     mesharet::core::modelRoleLabel(entry.role), entry.provider,
                                     entry.providerModelId, entry.reasoningEffort);
                    } else {
                        std::println("  {:22} [{}] {} -> {}", entry.id,
                                     mesharet::core::modelRoleLabel(entry.role), entry.provider,
                                     entry.providerModelId);
                    }
                }
                std::println("");
                std::println("Mode assignments:");
                for (const auto& profile : config.allProfiles()) {
                    if (profile.useRevisionLlm) {
                        std::println("  [{}] {:13} STT={} ({}), LLM={} ({}, reasoning_effort={})",
                                     profile.key, profile.label,
                                     profile.models.transcriptionCatalogId,
                                     profile.models.transcriptionModel,
                                     profile.models.revisionCatalogId, profile.models.revisionModel,
                                     profile.models.reasoningEffort);
                    } else {
                        std::println("  [{}] {:13} STT={} ({}), LLM=none", profile.key,
                                     profile.label, profile.models.transcriptionCatalogId,
                                     profile.models.transcriptionModel);
                    }
                }
                return EXIT_SUCCESS;
            }
            if (arg == "--export-models-md") {
                std::print("{}", mesharet::core::formatModelsDocumentationMarkdown());
                return EXIT_SUCCESS;
            }
            if (arg == "--write-models-md" && index + 1 < argc) {
                return runWriteModelsMd(argv[++index]);
            }
            if (arg == "--check-models-md" && index + 1 < argc) {
                return runCheckModelsMd(argv[++index]);
            }
            if (arg == "--mode" && index + 1 < argc) {
                mode = parseModeArg(argv[++index]);
                continue;
            }
            if (arg == "--language" && index + 1 < argc) {
                languageOverride = argv[++index];
                continue;
            }
            if (arg == "--record") {
                command = "record";
                continue;
            }
            if (arg == "--transcribe" && index + 1 < argc) {
                command = "transcribe";
                commandArg = argv[++index];
                continue;
            }
            if (arg == "--test-llm" && index + 1 < argc) {
                command = "testLlm";
                commandArg = argv[++index];
                continue;
            }
        }

        if (command == "record") {
            return runRecordMode(mode, languageOverride);
        }
        if (command == "transcribe") {
            return runTranscribeFileMode(commandArg, mode, languageOverride);
        }
        if (command == "testLlm") {
            return runTestLlmMode(commandArg, mode);
        }

        printUsage();
        return EXIT_FAILURE;
    } catch (const std::exception& error) {
        std::fputs("Fatal error: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputc('\n', stderr);
        return EXIT_FAILURE;
    } catch (...) {
        std::fputs("Fatal unknown error.\n", stderr);
        return EXIT_FAILURE;
    }
}
