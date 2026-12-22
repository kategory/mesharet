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
#include "core/httpClient.hpp"
#include "core/interactionModel.hpp"
#include "core/licenseInfo.hpp"
#include "core/mistralClient.hpp"
#include "core/promptAmendment.hpp"
#include "core/uiSpec.hpp"
#include "core/userConfig.hpp"
#include "core/vadAudioBuffer.hpp"
#include "core/versionInfo.hpp"
#include "core/wavEncoder.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <print>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace {

[[nodiscard]] bool expect(bool condition, std::string_view message) {
    if (!condition) {
        std::println(stderr, "FAIL: {}", message);
        return false;
    }
    return true;
}

class MockHttpClient final : public mesharet::core::IHttpClient {
public:
    int multipartCalls{0};
    int jsonCalls{0};
    int transientMultipartFailuresRemaining{0};
    std::string lastMultipartUrl;
    std::vector<mesharet::core::MultipartField> lastMultipartFields;
    std::string lastJsonUrl;
    std::string lastJsonBody;
    mesharet::core::HttpResponse nextMultipartResponse{200, R"({"text":"hallo welt"})"};
    mesharet::core::HttpResponse nextJsonResponse{
        200, R"({"choices":[{"message":{"content":"Hallo Welt!"}}]})"};

    [[nodiscard]] std::expected<mesharet::core::HttpResponse, std::string>
    postJson(std::string_view url, std::string_view /*bearerToken*/, std::string_view jsonBody,
             int /*timeoutMs*/) override {
        ++jsonCalls;
        lastJsonUrl = std::string{url};
        lastJsonBody = std::string{jsonBody};
        return nextJsonResponse;
    }

    [[nodiscard]] std::expected<mesharet::core::HttpResponse, std::string>
    postMultipart(std::string_view url, std::string_view /*bearerToken*/,
                  std::span<const mesharet::core::MultipartField> textFields,
                  std::string_view /*fileFieldName*/, std::string_view /*fileName*/,
                  std::string_view /*fileMimeType*/, std::span<const std::byte> /*fileBytes*/,
                  int /*timeoutMs*/) override {
        ++multipartCalls;
        lastMultipartUrl = std::string{url};
        lastMultipartFields.assign(textFields.begin(), textFields.end());
        if (transientMultipartFailuresRemaining > 0) {
            --transientMultipartFailuresRemaining;
            return mesharet::core::HttpResponse{
                502, R"({"message":"authentication service unreachable"})"};
        }
        return nextMultipartResponse;
    }
};

[[nodiscard]] bool testGreetingAndVersion() {
    const auto greeting = mesharet::core::getGreeting();
    if (!expect(greeting.has_value(), "getGreeting() must succeed")) {
        return false;
    }

    constexpr std::string_view expectedGreeting = "Hello World from mesharet (C++23 Core)!";
    if (!expect(*greeting == expectedGreeting, "getGreeting() text mismatch")) {
        return false;
    }

    return expect(!mesharet::core::versionInfo::version.empty(),
                  "versionInfo::version must not be empty");
}

[[nodiscard]] bool testLicenseInfo() {
    const std::string cliNotice = mesharet::core::formatCliVersionNotice("mesharet-cli");
    if (!expect(cliNotice.find("mesharet-cli ") != std::string::npos &&
                    cliNotice.find(mesharet::core::versionInfo::version) != std::string::npos &&
                    cliNotice.find("Copyright (C) 2026") != std::string::npos &&
                    cliNotice.find("License GPLv3+") != std::string::npos &&
                    cliNotice.find("https://gnu.org/licenses/gpl.html") != std::string::npos &&
                    cliNotice.find("NO WARRANTY") != std::string::npos,
                "formatCliVersionNotice must include version, copyright, GPLv3+, URL, and no "
                "warranty")) {
        return false;
    }

    const std::string about = mesharet::core::formatAboutSummary();
    return expect(about.find("Mesharet (משרת) v") != std::string::npos &&
                      about.find("by Kategory") != std::string::npos &&
                      about.find("Copyright (C) 2026") != std::string::npos &&
                      about.find("GPL-3.0-or-later") != std::string::npos &&
                      about.find("WITHOUT ANY WARRANTY") != std::string::npos &&
                      about.find("https://www.gnu.org/licenses/") != std::string::npos &&
                      about.find("THIRD_PARTY_LICENSES.md") != std::string::npos,
                  "formatAboutSummary must include Mesharet (משרת), Kategory, version, copyright, "
                  "GPLv3+, warranty disclaimer, license URL, and third-party license reference");
}

[[nodiscard]] bool testAiConfigAndPrompts() {
    using mesharet::core::builtInModelCatalog;
    using mesharet::core::DictationMode;
    using mesharet::core::findCatalogModel;
    using mesharet::core::formatModelsDocumentationMarkdown;
    using mesharet::core::ModelRole;
    using mesharet::core::PipelineConfig;
    using mesharet::core::resolveCatalogModel;
    namespace catalogIds = mesharet::core::catalogModelIds;

    const auto& catalog = builtInModelCatalog();
    if (!expect(catalog.size() >= 3U, "built-in model catalog must define core model entries")) {
        return false;
    }

    const auto sttEntry = resolveCatalogModel(catalogIds::standardTranscription);
    const auto stdLlmEntry = resolveCatalogModel(catalogIds::standardRevision);
    const auto edLlmEntry = resolveCatalogModel(catalogIds::editorialRevision);
    if (!expect(sttEntry.has_value() && sttEntry->role == ModelRole::transcription &&
                    !sttEntry->providerModelId.empty() && stdLlmEntry.has_value() &&
                    stdLlmEntry->role == ModelRole::revision &&
                    !stdLlmEntry->providerModelId.empty() && edLlmEntry.has_value() &&
                    edLlmEntry->role == ModelRole::revision &&
                    !edLlmEntry->providerModelId.empty() &&
                    !findCatalogModel("nonExistentCatalogEntry").has_value() &&
                    !resolveCatalogModel("nonExistentCatalogEntry").has_value(),
                "model catalog lookups must resolve built-in entries and reject unknown IDs")) {
        return false;
    }

    const PipelineConfig config;
    if (!expect(config.allProfiles().size() == 4U,
                "default mode registry must contain 4 built-in modes")) {
        return false;
    }

    const auto verbatimProfile = config.profileFor(DictationMode::verbatim);
    const auto copyEditProfile = config.profileFor(DictationMode::copyEdit);
    const auto editorialProfile = config.profileFor(DictationMode::editorial);
    const auto cliProfile = config.profileFor(DictationMode::commandLine);
    const auto promptifyProfile = mesharet::core::defaultPromptifyProfile();

    if (!expect(verbatimProfile.key == "V" && !verbatimProfile.useRevisionLlm &&
                    verbatimProfile.models.transcriptionCatalogId ==
                        catalogIds::standardTranscription &&
                    verbatimProfile.models.transcriptionModel == sttEntry->providerModelId &&
                    verbatimProfile.models.revisionCatalogId.empty() &&
                    verbatimProfile.models.revisionModel.empty(),
                "Verbatim must use key V, standardTranscription, and no revision LLM")) {
        return false;
    }

    if (!expect(copyEditProfile.key == "C" && copyEditProfile.useRevisionLlm &&
                    copyEditProfile.models.transcriptionCatalogId ==
                        catalogIds::standardTranscription &&
                    copyEditProfile.models.transcriptionModel == sttEntry->providerModelId &&
                    copyEditProfile.models.revisionCatalogId == catalogIds::standardRevision &&
                    copyEditProfile.models.revisionModel == stdLlmEntry->providerModelId &&
                    copyEditProfile.models.reasoningEffort == stdLlmEntry->reasoningEffort,
                "Copy Edit must pair standardTranscription with standardRevision")) {
        return false;
    }

    if (!expect(editorialProfile.key == "E" && editorialProfile.useRevisionLlm &&
                    editorialProfile.models.transcriptionCatalogId ==
                        catalogIds::standardTranscription &&
                    editorialProfile.models.transcriptionModel == sttEntry->providerModelId &&
                    editorialProfile.models.revisionCatalogId == catalogIds::editorialRevision &&
                    editorialProfile.models.revisionModel == edLlmEntry->providerModelId &&
                    editorialProfile.models.reasoningEffort == edLlmEntry->reasoningEffort,
                "Editorial must pair standardTranscription with editorialRevision")) {
        return false;
    }

    if (!expect(cliProfile.key == "T" && cliProfile.useRevisionLlm &&
                    !cliProfile.passEnterThrough &&
                    cliProfile.models.revisionCatalogId == catalogIds::standardRevision &&
                    cliProfile.models.revisionModel == stdLlmEntry->providerModelId &&
                    !cliProfile.contextBiasTerms.empty(),
                "Command Line must use key T, hold Enter, pair with standardRevision, and carry "
                "Bash context_bias terms")) {
        return false;
    }

    if (!expect(promptifyProfile.useRevisionLlm &&
                    promptifyProfile.models.transcriptionCatalogId ==
                        catalogIds::standardTranscription &&
                    promptifyProfile.models.revisionCatalogId == catalogIds::standardRevision,
                "Promptify must pair standardTranscription with standardRevision")) {
        return false;
    }

    const std::string generatedModelsMd = formatModelsDocumentationMarkdown();
    if (!expect(generatedModelsMd.find(sttEntry->providerModelId) != std::string::npos &&
                    generatedModelsMd.find(stdLlmEntry->providerModelId) != std::string::npos &&
                    generatedModelsMd.find(edLlmEntry->providerModelId) != std::string::npos &&
                    generatedModelsMd.find("standardTranscription") != std::string::npos &&
                    generatedModelsMd.find("Promptify") != std::string::npos &&
                    generatedModelsMd == formatModelsDocumentationMarkdown(),
                "formatModelsDocumentationMarkdown must deterministically include all catalog "
                "entries and mode assignments")) {
        return false;
    }

    // Verify Markdown prompts were embedded cleanly without copyright/SPDX/GPL license headers.
    for (const auto* profile : {&copyEditProfile, &editorialProfile, &cliProfile}) {
        if (!expect(!profile->systemPrompt.empty() &&
                        profile->systemPrompt.find("Copyright (C)") == std::string::npos &&
                        profile->systemPrompt.find("SPDX-License-Identifier") == std::string::npos,
                    "embedded Markdown prompts must be non-empty and strip copyright/SPDX headers")) {
            return false;
        }
    }

    if (!expect(copyEditProfile.systemPrompt.find("Do **NOT** place a trailing period") !=
                        std::string::npos &&
                    copyEditProfile.systemPrompt.find("Duplicate words") != std::string::npos &&
                    copyEditProfile.systemPrompt.find("Voice, tone, and formality") !=
                        std::string::npos,
                "Copy Edit prompt must cover non-sentence periods, duplicates, fillers, and tone")) {
        return false;
    }

    if (!expect(editorialProfile.systemPrompt.find("Spoken meta-instructions") !=
                        std::string::npos &&
                    editorialProfile.systemPrompt.find("Fact-checking") != std::string::npos,
                "Editorial prompt must cover spoken meta-instructions and fact-checking")) {
        return false;
    }

    if (!expect(cliProfile.systemPrompt.find("Linux Bash") != std::string::npos,
                "Command Line prompt must target Linux Bash syntax")) {
        return false;
    }

    if (!expect(mesharet::core::parseDictationModeId("verbatim") == DictationMode::verbatim &&
                    mesharet::core::parseDictationModeId("copyEdit") == DictationMode::copyEdit &&
                    mesharet::core::parseDictationModeId("editorial") == DictationMode::editorial &&
                    mesharet::core::parseDictationModeId("bash") == DictationMode::commandLine,
                "parseDictationModeId must resolve built-in mode IDs and aliases")) {
        return false;
    }

    const std::string withContext =
        mesharet::core::buildRevisionSystemPrompt(copyEditProfile, "Topic: GDPR and AI Act");
    if (!expect(withContext.find("GDPR and AI Act") != std::string::npos,
                "ad-hoc context prompt must be appended to system prompt")) {
        return false;
    }

    const std::string userMsg = mesharet::core::buildRevisionUserMessage("test text");
    return expect(userMsg.find("<transcript>") != std::string::npos &&
                      userMsg.find("test text") != std::string::npos &&
                      userMsg.find("</transcript>") != std::string::npos,
                  "user message must delimit raw transcript safely");
}

[[nodiscard]] bool testWavEncoder() {
    const std::array<std::int16_t, 4> pcm{0, 1000, -1000, 32767};
    const auto wav = mesharet::core::encodePcm16ToWav(pcm, 16000, 1);

    if (!expect(wav.size() == 44U + (pcm.size() * sizeof(std::int16_t)),
                "WAV byte size must equal 44-byte header + PCM data")) {
        return false;
    }

    const bool riffOk = wav[0] == std::byte{'R'} && wav[1] == std::byte{'I'} &&
                        wav[2] == std::byte{'F'} && wav[3] == std::byte{'F'};
    const bool waveOk = wav[8] == std::byte{'W'} && wav[9] == std::byte{'A'} &&
                        wav[10] == std::byte{'V'} && wav[11] == std::byte{'E'};
    return expect(riffOk && waveOk, "WAV header must contain valid RIFF/WAVE signatures");
}

[[nodiscard]] bool testVadAudioBuffer() {
    mesharet::core::VadConfig config{
        .sampleRateHz = 16000,
        .preRollMs = 100,
        .speechStartRmsThreshold = 0.02f,
        .minSpeechDurationMs = 20,
        .typingGateMs = 300,
        .maxUtteranceSeconds = 10,
    };
    mesharet::core::VadAudioBuffer vad(config);

    // 20 ms silence chunk (320 samples @ 16 kHz)
    std::vector<std::int16_t> quietChunk(320, 20);
    if (!expect(!vad.pushSamples(quietChunk, 1000) && !vad.hasSpeech(),
                "quiet audio must not trigger hasSpeech")) {
        return false;
    }

    // Loud chunk during typing gate must be ignored.
    vad.notifyTypingActivity(1010);
    std::vector<std::int16_t> loudChunk(320, 4000);
    if (!expect(!vad.pushSamples(loudChunk, 1100) && !vad.hasSpeech(),
                "loud audio inside typing gate must not trigger hasSpeech")) {
        return false;
    }

    // Loud chunk after typing gate expires triggers hasSpeech and keeps pre-roll samples.
    if (!expect(vad.pushSamples(loudChunk, 1400) && vad.hasSpeech(),
                "sustained speech after typing gate must trigger hasSpeech")) {
        return false;
    }

    const auto captured = vad.takeUtterance();
    if (!expect(!captured.empty() && !vad.hasSpeech(),
                "takeUtterance must return buffered audio and reset hasSpeech")) {
        return false;
    }

    // Discard path
    if (!expect(vad.pushSamples(loudChunk, 2000) && vad.hasSpeech(),
                "second speech burst must trigger hasSpeech")) {
        return false;
    }
    vad.discardUtterance();
    if (!expect(!vad.hasSpeech(), "discardUtterance must clear hasSpeech")) {
        return false;
    }

    // Adaptive noise-floor path: steady ambient fan noise (~0.044 RMS) must stay gray,
    // while genuine speech (~0.15 RMS) must trigger hasSpeech.
    mesharet::core::VadAudioBuffer noisyEnvVad(mesharet::core::VadConfig{
        .sampleRateHz = 16000,
        .preRollMs = 100,
        .speechStartRmsThreshold = 0.015f,
        .adaptiveNoiseFloor = true,
        .noiseFloorMultiplier = 2.0f,
        .maxInitialNoiseFloorSeed = 0.06f,
        .minSpeechDurationMs = 40,
        .typingGateMs = 300,
        .maxUtteranceSeconds = 10,
    });
    std::vector<std::int16_t> ambientNoiseChunk(320, 1440); // ~0.044 RMS
    for (int step = 0; step < 5; ++step) {
        if (!expect(!noisyEnvVad.pushSamples(ambientNoiseChunk, 3000U + (step * 20U)) &&
                        !noisyEnvVad.hasSpeech(),
                    "steady ambient noise must not falsely trigger hasSpeech")) {
            return false;
        }
    }
    std::vector<std::int16_t> speechChunk(320, 5200); // ~0.159 RMS
    (void)noisyEnvVad.pushSamples(speechChunk, 3200);
    return expect(noisyEnvVad.pushSamples(speechChunk, 3220) && noisyEnvVad.hasSpeech(),
                  "speech clearly above ambient noise floor must trigger hasSpeech");
}

[[nodiscard]] bool testMistralClientWithMockHttp() {
    MockHttpClient mockHttp;
    mesharet::core::MistralClient client(mockHttp, "test-api-key");

    const std::array<std::int16_t, 160> pcm{};
    const auto wav = mesharet::core::encodePcm16ToWav(pcm);

    // Verbatim mode: calls STT only.
    const auto verbatimResult =
        client.processUtterance(wav, mesharet::core::DictationMode::verbatim);
    if (!expect(verbatimResult.has_value() && !verbatimResult->usedRevisionLlm &&
                    verbatimResult->finalText == "hallo welt" && mockHttp.multipartCalls == 1 &&
                    mockHttp.jsonCalls == 0,
                "Verbatim mode must call transcription endpoint only")) {
        return false;
    }

    const auto stdRevisionEntry =
        mesharet::core::resolveCatalogModel(mesharet::core::catalogModelIds::standardRevision);
    const auto editorialRevisionEntry =
        mesharet::core::resolveCatalogModel(mesharet::core::catalogModelIds::editorialRevision);
    if (!expect(stdRevisionEntry.has_value() && editorialRevisionEntry.has_value(),
                "standardRevision and editorialRevision must resolve from catalog")) {
        return false;
    }

    // Copy Edit mode: calls STT + standardRevision with its catalog reasoning_effort.
    const auto copyEditResult =
        client.processUtterance(wav, mesharet::core::DictationMode::copyEdit);
    const std::string expectedStdModelJson =
        std::string{R"("model":")"} + stdRevisionEntry->providerModelId + R"(")";
    const std::string expectedStdReasoningJson =
        std::string{R"("reasoning_effort":")"} + stdRevisionEntry->reasoningEffort + R"(")";
    if (!expect(copyEditResult.has_value() && copyEditResult->usedRevisionLlm &&
                    copyEditResult->rawTranscript == "hallo welt" &&
                    copyEditResult->finalText == "Hallo Welt!" && mockHttp.multipartCalls == 2 &&
                    mockHttp.jsonCalls == 1 &&
                    mockHttp.lastJsonBody.find(expectedStdModelJson) != std::string::npos &&
                    mockHttp.lastJsonBody.find(expectedStdReasoningJson) != std::string::npos,
                "Copy Edit mode must call STT + standardRevision with catalog reasoning_effort")) {
        return false;
    }

    // Editorial mode: calls STT + editorialRevision with its catalog reasoning_effort.
    const auto editorialResult =
        client.processUtterance(wav, mesharet::core::DictationMode::editorial);
    const std::string expectedEdModelJson =
        std::string{R"("model":")"} + editorialRevisionEntry->providerModelId + R"(")";
    const std::string expectedEdReasoningJson =
        std::string{R"("reasoning_effort":")"} + editorialRevisionEntry->reasoningEffort + R"(")";
    if (!expect(editorialResult.has_value() && editorialResult->usedRevisionLlm &&
                    mockHttp.jsonCalls == 2 &&
                    mockHttp.lastJsonBody.find(expectedEdModelJson) != std::string::npos &&
                    mockHttp.lastJsonBody.find(expectedEdReasoningJson) != std::string::npos,
                "Editorial mode must call STT + editorialRevision with catalog reasoning_effort")) {
        return false;
    }

    // Command Line mode: sends repeated context_bias multipart fields and omits language for auto.
    const auto cliResult =
        client.processUtterance(wav, mesharet::core::DictationMode::commandLine);
    int contextBiasFieldCount = 0;
    bool hasLanguageField = false;
    for (const auto& field : mockHttp.lastMultipartFields) {
        if (field.name == "context_bias") {
            ++contextBiasFieldCount;
        } else if (field.name == "language") {
            hasLanguageField = true;
        }
    }
    if (!expect(cliResult.has_value() && contextBiasFieldCount >= 50 && !hasLanguageField,
                "Command Line must send repeated context_bias fields and omit language on auto")) {
        return false;
    }

    // Explicit transcriptionLanguage must be forwarded as a multipart 'language' field.
    mesharet::core::PipelineConfig pinnedLangConfig;
    pinnedLangConfig.transcriptionLanguage = "en";
    mesharet::core::MistralClient langClient(mockHttp, "test-api-key", pinnedLangConfig);
    (void)langClient.processUtterance(wav, mesharet::core::DictationMode::verbatim);
    bool foundEnLanguage = false;
    for (const auto& field : mockHttp.lastMultipartFields) {
        if (field.name == "language" && field.value == "en") {
            foundEnLanguage = true;
        }
    }
    if (!expect(foundEnLanguage, "pinned transcriptionLanguage must be sent as language field")) {
        return false;
    }

    // Transient HTTP 502 retry recovery
    mesharet::core::PipelineConfig fastRetryConfig;
    fastRetryConfig.api.maxTransientRetries = 2;
    fastRetryConfig.api.transientRetryDelayMs = 0;
    mesharet::core::MistralClient retryClient(mockHttp, "test-api-key", fastRetryConfig);
    mockHttp.transientMultipartFailuresRemaining = 1;
    const auto recovered =
        retryClient.processUtterance(wav, mesharet::core::DictationMode::verbatim);
    if (!expect(recovered.has_value() && recovered->finalText == "hallo welt",
                "transient HTTP 502 must be retried and succeed")) {
        return false;
    }

    // Error propagation
    mockHttp.nextMultipartResponse = {401, R"({"message":"Unauthorized"})"};
    const auto errResult = client.processUtterance(wav, mesharet::core::DictationMode::verbatim);
    return expect(!errResult.has_value() && errResult.error().find("HTTP 401") != std::string::npos,
                  "HTTP 4xx must return descriptive error");
}

[[nodiscard]] bool testHasSpeechAndControlKeys() {
    using mesharet::core::ControlKey;
    using mesharet::core::DictationMode;
    using mesharet::core::FollowUpKey;
    using mesharet::core::InteractionController;
    using mesharet::core::Stage;

    InteractionController controller;
    if (!expect(controller.currentStage() == Stage::idle && !controller.hasSpeech(),
                "initial stage must be idle without speech")) {
        return false;
    }

    if (!expect(!controller.shouldSwallowControlKey(ControlKey::enter) &&
                    !controller.shouldSwallowControlKey(ControlKey::escape),
                "idle stage must not swallow keys")) {
        return false;
    }

    // Toggle into Stage 1 (listening): live mode starts cleanly with hasSpeech == false.
    const auto start = controller.toggleListening();
    if (!expect(start.nextStage == Stage::listening && start.hudVisible && !controller.hasSpeech(),
                "toggleListening must enter listening stage with hasSpeech == false")) {
        return false;
    }

    // With hasSpeech == false, Space/Enter/Tab/Backspace/Arrows pass straight through 1:1.
    for (const ControlKey key :
         {ControlKey::space, ControlKey::enter, ControlKey::shiftEnter, ControlKey::tab,
          ControlKey::backspace, ControlKey::arrowUp, ControlKey::arrowDown, ControlKey::arrowLeft,
          ControlKey::arrowRight}) {
        if (!expect(!controller.shouldSwallowControlKey(key),
                    "control key must pass through when hasSpeech == false")) {
            return false;
        }
        const auto passthrough = controller.handleControlKey(key);
        if (!expect(!passthrough.consumed && !passthrough.commitBufferedAudio &&
                        passthrough.followUpKey == FollowUpKey::none,
                    "passthrough action must not consume or commit")) {
            return false;
        }
    }

    // Esc MUST still be swallowed even when hasSpeech == false.
    if (!expect(controller.shouldSwallowControlKey(ControlKey::escape),
                "Esc must always be swallowed in listening stage")) {
        return false;
    }

    // Enter with hasSpeech == true: commit audio + pass Enter through, reset hasSpeech -> false.
    (void)controller.setHasSpeech(true);
    const auto enterAction = controller.handleControlKey(ControlKey::enter);
    if (!expect(enterAction.consumed && enterAction.commitBufferedAudio &&
                    !enterAction.appendTrailingSpace &&
                    enterAction.followUpKey == FollowUpKey::enter && !controller.hasSpeech(),
                "Enter with speech must commit audio + Enter and reset hasSpeech")) {
        return false;
    }

    // Space: commit audio + deterministic trailing space, no follow-up key.
    (void)controller.setHasSpeech(true);
    const auto spaceAction = controller.handleControlKey(ControlKey::space);
    if (!expect(spaceAction.consumed && spaceAction.commitBufferedAudio &&
                    spaceAction.appendTrailingSpace &&
                    spaceAction.followUpKey == FollowUpKey::none && !controller.hasSpeech(),
                "Space must commit audio with trailing space and reset hasSpeech")) {
        return false;
    }

    // Shift+Enter & Tab & Arrow keys
    const std::pair<ControlKey, FollowUpKey> commitCases[] = {
        {ControlKey::shiftEnter, FollowUpKey::shiftEnter},
        {ControlKey::tab, FollowUpKey::tab},
        {ControlKey::arrowUp, FollowUpKey::arrowUp},
        {ControlKey::arrowDown, FollowUpKey::arrowDown},
        {ControlKey::arrowLeft, FollowUpKey::arrowLeft},
        {ControlKey::arrowRight, FollowUpKey::arrowRight},
    };
    for (const auto& [controlKey, expectedFollowUp] : commitCases) {
        (void)controller.setHasSpeech(true);
        const auto action = controller.handleControlKey(controlKey);
        if (!expect(action.consumed && action.commitBufferedAudio && !action.appendTrailingSpace &&
                        action.followUpKey == expectedFollowUp && !controller.hasSpeech(),
                    "commit key with speech must commit audio + expected follow-up key")) {
            return false;
        }
    }

    // Backspace discards buffered audio and resets hasSpeech.
    (void)controller.setHasSpeech(true);
    const auto backspaceAction = controller.handleControlKey(ControlKey::backspace);
    if (!expect(backspaceAction.consumed && backspaceAction.discardBufferedAudio &&
                    !backspaceAction.commitBufferedAudio && !controller.hasSpeech() &&
                    controller.currentStage() == Stage::listening,
                "Backspace with speech must discard audio and stay in listening")) {
        return false;
    }

    // Command-Line mode: Enter commits audio without passing Enter through.
    (void)controller.setMode(DictationMode::commandLine);
    (void)controller.setHasSpeech(true);
    const auto cliEnterAction = controller.handleControlKey(ControlKey::enter);
    if (!expect(cliEnterAction.consumed && cliEnterAction.commitBufferedAudio &&
                    cliEnterAction.followUpKey == FollowUpKey::none && !controller.hasSpeech(),
                "Enter in Command Line mode must hold Enter back")) {
        return false;
    }

    // Esc exits listening mode -> Stage 0 idle.
    const auto escAction = controller.handleControlKey(ControlKey::escape);
    return expect(escAction.consumed && escAction.nextStage == Stage::idle &&
                      !escAction.hudVisible && controller.currentStage() == Stage::idle,
                  "Esc must exit listening stage and hide HUD");
}

[[nodiscard]] bool testMouseAndFocusSafetyNet() {
    using mesharet::core::InteractionController;
    using mesharet::core::Stage;

    InteractionController controller;
    (void)controller.enterListening();

    // Same-window click with hasSpeech == false & empty pipeline: allowed, stays in Stage 1.
    const auto allowedClick = controller.handleSameWindowClick(false);
    if (!expect(!allowedClick.consumed && !allowedClick.rescuePendingToClipboard &&
                    allowedClick.nextStage == Stage::listening &&
                    controller.currentStage() == Stage::listening,
                "same-window click without speech/pipeline must stay listening")) {
        return false;
    }

    // Same-window click with hasSpeech == true: rescues buffered audio to clipboard.
    (void)controller.setHasSpeech(true);
    const auto pendingSpeechClick = controller.handleSameWindowClick(false);
    if (!expect(pendingSpeechClick.consumed && pendingSpeechClick.commitBufferedAudio &&
                    pendingSpeechClick.rescuePendingToClipboard && !controller.hasSpeech() &&
                    controller.currentStage() == Stage::listening,
                "same-window click with speech must rescue to clipboard and stay listening")) {
        return false;
    }

    // Same-window click with active pipeline: redirects pipeline results to clipboard.
    const auto busyPipelineClick = controller.handleSameWindowClick(true);
    if (!expect(busyPipelineClick.consumed && busyPipelineClick.cancelPendingPipeline &&
                    busyPipelineClick.rescuePendingToClipboard &&
                    controller.currentStage() == Stage::listening,
                "same-window click during active pipeline must redirect to clipboard")) {
        return false;
    }

    // Cross-window switch with no pending speech/pipeline: immediately exits Stage 1, hides HUD.
    const auto cleanSwitch = controller.handleWindowSwitch(false);
    if (!expect(cleanSwitch.consumed && !cleanSwitch.rescuePendingToClipboard &&
                    cleanSwitch.nextStage == Stage::idle && !cleanSwitch.hudVisible &&
                    controller.currentStage() == Stage::idle,
                "clean window switch must exit listening and hide HUD")) {
        return false;
    }

    // Cross-window switch with pending speech: rescues to clipboard, temporary alert HUD, exits.
    (void)controller.enterListening();
    (void)controller.setHasSpeech(true);
    const auto speechSwitch = controller.handleWindowSwitch(false);
    return expect(speechSwitch.consumed && speechSwitch.commitBufferedAudio &&
                      speechSwitch.rescuePendingToClipboard &&
                      speechSwitch.nextStage == Stage::idle && speechSwitch.hudVisible &&
                      speechSwitch.hudTemporaryAlert && controller.currentStage() == Stage::idle,
                  "window switch with pending speech must rescue to clipboard, alert, and exit");
}

[[nodiscard]] bool testDoubleEnterSafety() {
    using mesharet::core::ControlKey;
    using mesharet::core::FollowUpKey;
    using mesharet::core::InteractionConfig;
    using mesharet::core::InteractionController;

    InteractionController controller(InteractionConfig{
        .doubleEnterSafety = true,
    });
    (void)controller.enterListening();
    (void)controller.setHasSpeech(true);

    const auto firstEnter = controller.handleControlKey(ControlKey::enter);
    if (!expect(firstEnter.consumed && firstEnter.commitBufferedAudio &&
                    firstEnter.followUpKey == FollowUpKey::none && !controller.hasSpeech(),
                "Double-Enter 1st Enter must commit text only")) {
        return false;
    }

    if (!expect(controller.shouldSwallowControlKey(ControlKey::enter),
                "Double-Enter must swallow 2nd Enter while awaitingSecondEnter")) {
        return false;
    }

    const auto secondEnter = controller.handleControlKey(ControlKey::enter);
    return expect(secondEnter.consumed && !secondEnter.commitBufferedAudio &&
                      secondEnter.sendFollowUpImmediately &&
                      secondEnter.followUpKey == FollowUpKey::enter,
                  "Double-Enter 2nd Enter must pass Enter through immediately");
}

[[nodiscard]] std::filesystem::path makeTestTempDir() {
    std::filesystem::path baseDir;
#if defined(_WIN32)
    char* rawTemp = nullptr;
    std::size_t rawLen = 0;
    if (_dupenv_s(&rawTemp, &rawLen, "KATEGORY_TEMPORARY") == 0 && rawTemp != nullptr) {
        if (rawTemp[0] != '\0') {
            baseDir = std::filesystem::path(rawTemp) / "mesharet" / "temp";
        }
        std::free(rawTemp);
    }
#else
    if (const char* rawTemp = std::getenv("KATEGORY_TEMPORARY");
        rawTemp != nullptr && rawTemp[0] != '\0') {
        baseDir = std::filesystem::path(rawTemp) / "mesharet" / "temp";
    }
#endif
    if (baseDir.empty()) {
        baseDir = std::filesystem::temp_directory_path() / "mesharet";
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return baseDir / ("testUserConfig_" + std::to_string(stamp));
}

[[nodiscard]] bool testUserConfigAndApiKeyPrecedence() {
    const std::filesystem::path tempDir = makeTestTempDir();
    const std::filesystem::path configPath = tempDir / "nested" / "config.json";
    struct TempDirCleanup {
        std::filesystem::path dir;
        ~TempDirCleanup() {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } cleanup{tempDir};

    // Missing config file yields empty UserConfig, not an error.
    const auto missingLoad = mesharet::core::loadUserConfigFromFile(configPath);
    if (!expect(missingLoad.has_value() && missingLoad->mistralApiKey.empty(),
                "missing config.json must load as empty UserConfig")) {
        return false;
    }

    // Missing both env var and config key returns descriptive error.
    const auto unresolved = mesharet::core::resolveMistralApiKeyFrom(std::nullopt, configPath);
    if (!expect(!unresolved.has_value(),
                "resolveMistralApiKeyFrom must fail when neither env nor config.json has a key")) {
        return false;
    }

    // Save config.json (with surrounding whitespace trimmed) and reload.
    const auto saveResult = mesharet::core::saveUserConfigToFile(
        configPath, mesharet::core::UserConfig{.mistralApiKey = "  cfg-secret-key  "});
    if (!expect(saveResult.has_value(), "saveUserConfigToFile must succeed")) {
        return false;
    }

#if !defined(_WIN32)
    struct stat fileStat{};
    if (!expect(::stat(configPath.c_str(), &fileStat) == 0 && (fileStat.st_mode & 0777) == 0600,
                "config.json on POSIX/Linux must have strict 0600 file permissions")) {
        return false;
    }
#endif

    const auto loaded = mesharet::core::loadUserConfigFromFile(configPath);
    if (!expect(loaded.has_value() && loaded->mistralApiKey == "cfg-secret-key",
                "loadUserConfigFromFile must return trimmed saved API key")) {
        return false;
    }

    // Fallback to config.json when env var is unset or blank.
    const auto fromConfig = mesharet::core::resolveMistralApiKeyFrom(std::nullopt, configPath);
    if (!expect(fromConfig.has_value() && *fromConfig == "cfg-secret-key",
                "resolveMistralApiKeyFrom must use config.json when env var is unset")) {
        return false;
    }
    const auto fromConfigWhitespaceEnv =
        mesharet::core::resolveMistralApiKeyFrom(std::string_view{"   "}, configPath);
    if (!expect(fromConfigWhitespaceEnv.has_value() &&
                    *fromConfigWhitespaceEnv == "cfg-secret-key",
                "resolveMistralApiKeyFrom must ignore whitespace-only env var")) {
        return false;
    }

    // Precedence: environment variable overrides config.json.
    const auto fromEnvOverride = mesharet::core::resolveMistralApiKeyFrom(
        std::string_view{" env-override-key "}, configPath);
    if (!expect(fromEnvOverride.has_value() && *fromEnvOverride == "env-override-key",
                "MISTRAL_API_KEY env var must override config.json")) {
        return false;
    }

    // Unknown JSON keys must be preserved across saves.
    {
        std::ofstream seed(configPath, std::ios::binary | std::ios::trunc);
        seed << R"({"futureSetting": 42, "mistralApiKey": "old-key"})";
    }
    const auto preserveSave = mesharet::core::saveUserConfigToFile(
        configPath, mesharet::core::UserConfig{.mistralApiKey = "new-key"});
    if (!expect(preserveSave.has_value(), "saving over existing config.json must succeed")) {
        return false;
    }
    {
        std::ifstream verify(configPath, std::ios::binary);
        const std::string raw((std::istreambuf_iterator<char>(verify)),
                              std::istreambuf_iterator<char>());
        if (!expect(raw.find("\"futureSetting\": 42") != std::string::npos &&
                        raw.find("\"mistralApiKey\": \"new-key\"") != std::string::npos,
                    "saveUserConfigToFile must preserve unknown fields while updating key")) {
            return false;
        }
    }

    // Malformed JSON must fail cleanly.
    const std::filesystem::path badPath = tempDir / "bad.json";
    {
        std::ofstream badFile(badPath, std::ios::binary | std::ios::trunc);
        badFile << "{not valid json";
    }
    const auto badLoad = mesharet::core::loadUserConfigFromFile(badPath);
    return expect(!badLoad.has_value(), "malformed config.json must return an error");
}

bool testUiSpecAndJsonSerialization() {
    using namespace mesharet::core;

    // 1. Listening HUD snapshot must contain 8 pills: Mic, V, C, E, T, Ctx, i, Esc.
    const HudSnapshot listeningHud = buildHudSnapshot(
        HudVisualState::listeningFree, DictationMode::editorial, "Listening freely", true);
    if (!expect(listeningHud.visible && listeningHud.pills.size() == 8U,
                "listening HUD snapshot must expose 8 semantic pills")) {
        return false;
    }
    if (!expect(!listeningHud.pills[0].isClickable() && listeningHud.pills[0].label == "Mic" &&
                    listeningHud.pills[0].sizeHint == UiSizeHint::wide,
                "first HUD pill must be the non-clickable wide Mic status indicator")) {
        return false;
    }
    if (!expect(listeningHud.pills[3].label == "E" && listeningHud.pills[3].active &&
                    listeningHud.pills[3].tone == UiTone::active,
                "active mode pill must be marked active with semantic active tone")) {
        return false;
    }
    for (const auto& pill : listeningHud.pills) {
        if (pill.isClickable()) {
            const auto parsed = parseUiAction(pill.actionId);
            if (!expect(parsed.has_value(), "every clickable HUD pill actionId must parse cleanly")) {
                return false;
            }
        }
    }

    // 2. Speech-ready and processing HUD snapshots update semantic tones & labels.
    const HudSnapshot speechHud = buildHudSnapshot(
        HudVisualState::speechReady, DictationMode::copyEdit, "Speech buffered", true);
    if (!expect(speechHud.dotTone == UiTone::urgent && !speechHud.pills.empty() &&
                    speechHud.pills[0].label == "Speech" &&
                    speechHud.pills[0].tone == UiTone::attention,
                "speechReady HUD must use urgent dot tone and attention Speech pill")) {
        return false;
    }

    const HudSnapshot processingHud =
        buildHudSnapshot(HudVisualState::processing, DictationMode::copyEdit, "Working", true);
    if (!expect(processingHud.borderTone == UiTone::processing && !processingHud.pills.empty() &&
                    processingHud.pills[0].label == "AI...",
                "processing HUD must use processing border tone and AI... pill")) {
        return false;
    }

    // 3. Clipboard alert HUD hides pills and uses attention tones.
    const HudSnapshot alertHud =
        buildHudSnapshot(HudVisualState::clipboardAlert, DictationMode::copyEdit, "Copied", true);
    if (!expect(alertHud.pills.empty() && alertHud.borderTone == UiTone::attention,
                "clipboardAlert HUD must hide pills and use attention border tone")) {
        return false;
    }

    // 4. Tray menu spec must reflect stage, active mode, autostart, and valid action IDs.
    const TrayMenuSpec trayMenu =
        buildTrayMenuSpec(Stage::listening, DictationMode::commandLine, true);
    bool sawListeningStopLabel = false;
    bool sawCheckedCliMode = false;
    bool sawCheckedAutostart = false;
    int separatorCount = 0;
    for (const auto& item : trayMenu.items) {
        if (item.kind == TrayMenuItemKind::separator) {
            ++separatorCount;
            continue;
        }
        const auto parsed = parseUiAction(item.actionId);
        if (!expect(parsed.has_value(), "every non-separator tray menu item must parse cleanly")) {
            return false;
        }
        if (item.id == "toggleListening" && item.label.find("Stop Listening") != std::string::npos) {
            sawListeningStopLabel = true;
        }
        if (item.kind == TrayMenuItemKind::radio && item.id == "mode.commandLine" && item.checked) {
            sawCheckedCliMode = true;
        }
        if (item.kind == TrayMenuItemKind::toggle && item.id == "autostart" && item.checked) {
            sawCheckedAutostart = true;
        }
    }
    if (!expect(separatorCount == 2 && sawListeningStopLabel && sawCheckedCliMode &&
                    sawCheckedAutostart,
                "tray menu spec must include separators, Stop label, checked mode, and autostart")) {
        return false;
    }

    // 5. About info spec must mirror core versionInfo and licenseInfo.
    const AboutInfoSpec aboutInfo = buildAboutInfoSpec();
    if (!expect(aboutInfo.version == versionInfo::version &&
                    aboutInfo.displayName == licenseInfo::applicationDisplayName &&
                    aboutInfo.copyright == licenseInfo::copyrightLine,
                "AboutInfoSpec must mirror core versionInfo and licenseInfo")) {
        return false;
    }

    // 6. JSON serialization for Linux D-Bus bridge must contain structured fields.
    const DesktopUiSnapshot uiSnapshot =
        buildDesktopUiSnapshot(Stage::listening, HudVisualState::speechReady,
                               DictationMode::verbatim, "Speech ready", true, false, true, true);
    const std::string uiJson = serializeDesktopUiSnapshotJson(uiSnapshot);
    const std::string aboutJson = serializeAboutInfoJson(aboutInfo);
    const std::string dialogJson =
        serializeTextEditDialogJson(buildPromptAmendmentDialogSpec("Use formal German."));
    return expect(uiJson.find("\"trayMenu\"") != std::string::npos &&
                      uiJson.find("\"pills\"") != std::string::npos &&
                      uiJson.find("\"mode.select:verbatim\"") != std::string::npos &&
                      uiJson.find("\"sizeHint\":\"compact\"") != std::string::npos &&
                      aboutJson.find(std::string{versionInfo::version}) != std::string::npos &&
                      dialogJson.find("\"prompt.save\"") != std::string::npos &&
                      dialogJson.find("Use formal German.") != std::string::npos,
                  "serialized UI, About, and TextEditDialog JSON must include expected fields");
}

bool testPromptAmendmentFeature() {
    using namespace mesharet::core;

    // 1. State machine transitions: empty -> recording -> abort -> empty.
    PromptAmendmentController promptCtrl(16000U, 60U);
    if (!expect(promptCtrl.state() == PromptAmendmentState::empty && !promptCtrl.isRecording(),
                "fresh PromptAmendmentController must start in empty state")) {
        return false;
    }
    if (!expect(promptCtrl.beginRecording() && promptCtrl.isRecording() &&
                    !promptCtrl.beginRecording(),
                "beginRecording must transition to recording and reject double start")) {
        return false;
    }
    if (!expect(promptCtrl.abortRecording() && promptCtrl.state() == PromptAmendmentState::empty,
                "abortRecording must cleanly restore empty state")) {
        return false;
    }

    // 2. Silent/empty prompt recording fails cleanly and restores previous state.
    if (!expect(promptCtrl.beginRecording(), "beginRecording must succeed from empty")) {
        return false;
    }
    const std::vector<std::int16_t> silence(3200U, 0);
    (void)promptCtrl.pushAudioSamples(silence);
    const auto silentRes = promptCtrl.finishRecordingForProcessing();
    if (!expect(!silentRes.has_value() && promptCtrl.state() == PromptAmendmentState::empty,
                "silent prompt recording must return an error and restore prior state")) {
        return false;
    }

    // 3. Dictation buffer preservation while recording a Prompt Amendment.
    VadAudioBuffer vadBuffer(VadConfig{
        .sampleRateHz = 16000U,
        .preRollMs = 50U,
        .speechStartRmsThreshold = 0.02f,
        .adaptiveNoiseFloor = false,
        .minSpeechDurationMs = 20U,
        .typingGateMs = 0U,
        .maxUtteranceSeconds = 10U,
    });
    const std::vector<std::int16_t> dictationChunk(1600U, 8000);
    const std::vector<std::int16_t> promptChunk(3200U, 12000);
    if (!expect(vadBuffer.pushSamples(dictationChunk, 100U) && vadBuffer.hasSpeech(),
                "dictation audio must activate VadAudioBuffer")) {
        return false;
    }
    if (!expect(promptCtrl.beginRecording(), "beginRecording must succeed during dictation")) {
        return false;
    }
    // Route audio exclusively to promptCtrl while recording; vadBuffer stays paused.
    if (!expect(promptCtrl.pushAudioSamples(promptChunk),
                "promptCtrl must accept audio samples during recording")) {
        return false;
    }
    const auto capturedPrompt = promptCtrl.finishRecordingForProcessing();
    if (!expect(capturedPrompt.has_value() && capturedPrompt->size() == promptChunk.size() &&
                    promptCtrl.isProcessing() && !promptCtrl.beginRecording(),
                "finishRecordingForProcessing must return prompt samples and lock processing")) {
        return false;
    }
    // Verify dictation buffer was completely untouched by prompt recording (zero 12000 samples).
    const auto preservedDictation = vadBuffer.takeUtterance();
    bool onlyDictationSamples = !preservedDictation.empty();
    for (const std::int16_t sample : preservedDictation) {
        if (sample != 8000) {
            onlyDictationSamples = false;
            break;
        }
    }
    if (!expect(onlyDictationSamples,
                "dictation VadAudioBuffer must remain intact during prompt recording")) {
        return false;
    }

    // 4. Failed processing restores previous state; completed processing activates amendment.
    promptCtrl.failProcessing();
    if (!expect(promptCtrl.state() == PromptAmendmentState::empty,
                "failProcessing must restore prior empty state")) {
        return false;
    }
    if (!expect(promptCtrl.beginRecording() && promptCtrl.pushAudioSamples(promptChunk) &&
                    promptCtrl.finishRecordingForProcessing().has_value(),
                "second prompt recording must enter processing")) {
        return false;
    }
    promptCtrl.completeProcessing("  Use C++23 terminology and formal German.  ");
    if (!expect(promptCtrl.state() == PromptAmendmentState::active &&
                    promptCtrl.currentAmendment() == "Use C++23 terminology and formal German.",
                "completeProcessing must trim, store, and activate the amendment")) {
        return false;
    }

    // 5. HUD pill states including Verbatim dimming.
    const HudSnapshot activeCopyEditHud = buildHudSnapshot(
        HudVisualState::listeningFree, DictationMode::copyEdit, "Listening", true,
        PromptAmendmentState::active, promptCtrl.currentAmendment());
    const HudSnapshot activeVerbatimHud = buildHudSnapshot(
        HudVisualState::listeningFree, DictationMode::verbatim, "Listening", true,
        PromptAmendmentState::active, promptCtrl.currentAmendment());
    const HudSnapshot processingHud = buildHudSnapshot(
        HudVisualState::listeningFree, DictationMode::editorial, "Processing", true,
        PromptAmendmentState::processing, promptCtrl.currentAmendment());
    if (!expect(activeCopyEditHud.pills[5].tone == UiTone::attention &&
                    activeVerbatimHud.pills[5].tone == UiTone::attentionMuted &&
                    !processingHud.pills[5].isClickable() && processingHud.pills[5].label == "...",
                "Ctx pill must be attention in C/E/T, attentionMuted in V, and locked in processing")) {
        return false;
    }

    // 6. Mode prompt embedding (C, E, T) and Verbatim (V) exclusion.
    const PipelineConfig aiCfg{};
    const std::string amendment = promptCtrl.currentAmendment();
    for (const DictationMode mode :
         {DictationMode::copyEdit, DictationMode::editorial, DictationMode::commandLine}) {
        const std::string embedded =
            buildRevisionSystemPrompt(aiCfg.profileFor(mode), amendment);
        if (!expect(embedded.find("<user_context>\n" + amendment + "\n</user_context>") !=
                            std::string::npos &&
                        embedded.find("NEVER violate the core output contract") !=
                            std::string::npos,
                    "modes C, E, and T must embed <user_context> and preserve output contract")) {
            return false;
        }
    }
    const std::string verbatimPrompt =
        buildRevisionSystemPrompt(aiCfg.profileFor(DictationMode::verbatim), amendment);
    if (!expect(verbatimPrompt.find("<user_context>") == std::string::npos,
                "Verbatim mode must never embed the Prompt Amendment")) {
        return false;
    }

    // 7. Config persistence (save, preserve across API key save, and delete).
    const std::filesystem::path tempConfigPath =
        std::filesystem::temp_directory_path() / "mesharet_test_prompt_amendment.json";
    std::error_code ec;
    std::filesystem::remove(tempConfigPath, ec);
    const auto saveKeyRes =
        saveUserConfigToFile(tempConfigPath, UserConfig{.mistralApiKey = "sk-keep-me"});
    const auto savePromptRes = savePromptAmendmentToFile(tempConfigPath, amendment);
    const auto loaded1 = loadUserConfigFromFile(tempConfigPath);
    if (!expect(saveKeyRes.has_value() && savePromptRes.has_value() && loaded1.has_value() &&
                    loaded1->mistralApiKey == "sk-keep-me" &&
                    loaded1->promptAmendment == amendment,
                "savePromptAmendmentToFile must persist amendment alongside mistralApiKey")) {
        std::filesystem::remove(tempConfigPath, ec);
        return false;
    }
    // Updating API key alone must NOT wipe saved promptAmendment.
    const auto resaveKeyRes =
        saveUserConfigToFile(tempConfigPath, UserConfig{.mistralApiKey = "sk-updated"});
    const auto loaded2 = loadUserConfigFromFile(tempConfigPath);
    if (!expect(resaveKeyRes.has_value() && loaded2.has_value() &&
                    loaded2->mistralApiKey == "sk-updated" &&
                    loaded2->promptAmendment == amendment,
                "saving API key must preserve existing promptAmendment")) {
        std::filesystem::remove(tempConfigPath, ec);
        return false;
    }
    // Clearing promptAmendment must remove it while preserving mistralApiKey.
    const auto clearRes = savePromptAmendmentToFile(tempConfigPath, "");
    const auto loaded3 = loadUserConfigFromFile(tempConfigPath);
    std::filesystem::remove(tempConfigPath, ec);
    if (!expect(clearRes.has_value() && loaded3.has_value() &&
                    loaded3->mistralApiKey == "sk-updated" && loaded3->promptAmendment.empty(),
                "clearing promptAmendment must delete it while preserving mistralApiKey")) {
        return false;
    }

    // 8. End-to-end MistralClient::processPromptAmendment with MockHttpClient.
    MockHttpClient mockHttp;
    mockHttp.nextMultipartResponse = HttpResponse{
        .statusCode = 200,
        .body = R"({"text":"Please use formal German and Kubernetes terminology."})",
    };
    mockHttp.nextJsonResponse = HttpResponse{
        .statusCode = 200,
        .body = R"({"choices":[{"message":{"content":"- Write in formal German.\n- Use standard Kubernetes terminology."}}]})",
    };
    MistralClient mistral(mockHttp, "sk-test-promptify");
    const std::vector<std::byte> dummyWav = encodePcm16ToWav(promptChunk, 16000U, 1U);
    const auto promptifyRes = mistral.processPromptAmendment(dummyWav);
    return expect(promptifyRes.has_value() &&
                      promptifyRes->find("Kubernetes") != std::string::npos &&
                      mockHttp.lastJsonBody.find("prompt engineer for Mesharet") !=
                          std::string::npos,
                  "processPromptAmendment must run Voxtral STT followed by Promptify LLM");
}

} // namespace

int main() {
    try {
        if (!testGreetingAndVersion()) {
            return EXIT_FAILURE;
        }
        if (!testLicenseInfo()) {
            return EXIT_FAILURE;
        }
        if (!testAiConfigAndPrompts()) {
            return EXIT_FAILURE;
        }
        if (!testWavEncoder()) {
            return EXIT_FAILURE;
        }
        if (!testVadAudioBuffer()) {
            return EXIT_FAILURE;
        }
        if (!testMistralClientWithMockHttp()) {
            return EXIT_FAILURE;
        }
        if (!testHasSpeechAndControlKeys()) {
            return EXIT_FAILURE;
        }
        if (!testMouseAndFocusSafetyNet()) {
            return EXIT_FAILURE;
        }
        if (!testDoubleEnterSafety()) {
            return EXIT_FAILURE;
        }
        if (!testUserConfigAndApiKeyPrecedence()) {
            return EXIT_FAILURE;
        }
        if (!testUiSpecAndJsonSerialization()) {
            return EXIT_FAILURE;
        }
        if (!testPromptAmendmentFeature()) {
            return EXIT_FAILURE;
        }
        {
            using mesharet::core::ConfigPromptTrigger;
            using mesharet::core::shouldPromptForApiKey;

            // Model does not require API key -> never prompt.
            if (!expect(!shouldPromptForApiKey(ConfigPromptTrigger::startup, false, false, false) &&
                            !shouldPromptForApiKey(ConfigPromptTrigger::usageAttempt, false, false,
                                                   false),
                        "shouldPromptForApiKey must be false when model does not require key")) {
                return EXIT_FAILURE;
            }
            // Key already provided -> never prompt.
            if (!expect(!shouldPromptForApiKey(ConfigPromptTrigger::startup, true, true, false) &&
                            !shouldPromptForApiKey(ConfigPromptTrigger::usageAttempt, true, true,
                                                   true),
                        "shouldPromptForApiKey must be false when key is already resolved")) {
                return EXIT_FAILURE;
            }
            // Key missing & not deferred -> prompt on startup and usageAttempt.
            if (!expect(shouldPromptForApiKey(ConfigPromptTrigger::startup, true, false, false) &&
                            shouldPromptForApiKey(ConfigPromptTrigger::usageAttempt, true, false,
                                                  false),
                        "shouldPromptForApiKey must prompt on startup & usage when not deferred")) {
                return EXIT_FAILURE;
            }
            // Key missing & deferred ("Later") -> suppress startup, STILL prompt on usageAttempt.
            if (!expect(!shouldPromptForApiKey(ConfigPromptTrigger::startup, true, false, true) &&
                            shouldPromptForApiKey(ConfigPromptTrigger::usageAttempt, true, false,
                                                  true),
                        "shouldPromptForApiKey must skip startup when deferred but prompt on use")) {
                return EXIT_FAILURE;
            }

            // Round-trip apiKeyPromptDeferred persistence in config.json.
            const auto tempPath =
                std::filesystem::temp_directory_path() / "mesharet_test_defer_config.json";
            std::error_code ec;
            std::filesystem::remove(tempPath, ec);

            const auto deferSave = mesharet::core::saveUserConfigToFile(
                tempPath, mesharet::core::UserConfig{.mistralApiKey = "",
                                                     .transcriptionLanguage = "de",
                                                     .apiKeyPromptDeferred = true});
            const auto deferLoaded = mesharet::core::loadUserConfigFromFile(tempPath);
            if (!expect(deferSave.has_value() && deferLoaded.has_value() &&
                            deferLoaded->apiKeyPromptDeferred &&
                            deferLoaded->transcriptionLanguage == "de",
                        "apiKeyPromptDeferred=true must round-trip in config.json")) {
                std::filesystem::remove(tempPath, ec);
                return EXIT_FAILURE;
            }

            // Saving a non-empty API key must clear apiKeyPromptDeferred back to false.
            const auto keySave = mesharet::core::saveUserConfigToFile(
                tempPath, mesharet::core::UserConfig{.mistralApiKey = "sk-test-123",
                                                     .transcriptionLanguage = "de",
                                                     .apiKeyPromptDeferred = true});
            const auto keyLoaded = mesharet::core::loadUserConfigFromFile(tempPath);
            std::filesystem::remove(tempPath, ec);
            if (!expect(keySave.has_value() && keyLoaded.has_value() &&
                            !keyLoaded->apiKeyPromptDeferred &&
                            keyLoaded->mistralApiKey == "sk-test-123",
                        "saving a non-empty API key must clear apiKeyPromptDeferred")) {
                return EXIT_FAILURE;
            }
        }

        std::println("PASS: mesharetCore v{} (commit {})", mesharet::core::versionInfo::version,
                     mesharet::core::versionInfo::gitCommit);
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::fputs("FAIL: unhandled exception: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputc('\n', stderr);
        return EXIT_FAILURE;
    } catch (...) {
        std::fputs("FAIL: unhandled unknown exception.\n", stderr);
        return EXIT_FAILURE;
    }
}
