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

#include <cstddef>
#include <cstdint>
#include <expected>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::core {

enum class PromptAmendmentState : std::uint8_t {
    empty,
    recording,
    processing,
    active,
};

// Thread-safe state machine and isolated PCM16 capture buffer for voice-recorded
// Prompt Amendments. Audio pushed here never enters VadAudioBuffer, ensuring any
// buffered dictation remains completely preserved and paused during prompt capture.
class PromptAmendmentController {
public:
    explicit PromptAmendmentController(std::uint32_t sampleRateHz = 16000,
                                       std::size_t maxRecordingSeconds = 60);

    void loadSavedAmendment(std::string_view text);

    [[nodiscard]] PromptAmendmentState state() const noexcept;
    [[nodiscard]] bool isRecording() const noexcept;
    [[nodiscard]] bool isProcessing() const noexcept;
    [[nodiscard]] bool hasActiveAmendment() const noexcept;
    [[nodiscard]] std::string currentAmendment() const;

    // Transitions empty/active -> recording without altering savedAmendment.
    // Returns false if already recording or processing.
    [[nodiscard]] bool beginRecording();

    // Appends PCM16 mono samples while in the recording state. Returns false if not recording.
    bool pushAudioSamples(std::span<const std::int16_t> samples);

    // Aborts an active recording and restores empty/active based on savedAmendment.
    // Returns true if a recording was active and aborted.
    bool abortRecording();

    // Stops recording, validates non-empty/non-silent audio, and transitions to processing.
    // On error (not recording, empty, or silent), restores the prior empty/active state.
    [[nodiscard]] std::expected<std::vector<std::int16_t>, std::string>
    finishRecordingForProcessing();

    // Completes processing with the Promptify LLM output and stores it as the active amendment.
    void completeProcessing(std::string_view processedAmendment);

    // Restores empty/active after a failed STT or Promptify API call.
    void failProcessing();

    // Direct manual update (e.g., from the edit/view dialog). Trims whitespace; empty clears it.
    void setAmendment(std::string_view text);
    void clearAmendment();

private:
    std::size_t maxSamples{16000U * 60U};
    mutable std::mutex mutex;
    PromptAmendmentState currentState{PromptAmendmentState::empty};
    std::string savedAmendment;
    std::vector<std::int16_t> recordedSamples;

    [[nodiscard]] PromptAmendmentState idleStateForSavedLocked() const noexcept;
};

} // namespace mesharet::core
