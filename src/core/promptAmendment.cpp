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

#include "core/promptAmendment.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace mesharet::core {

namespace {

constexpr float minPromptSpeechRms = 0.004f;
constexpr std::size_t minPromptSamples = 1600U; // 100 ms at 16 kHz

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

    return std::string{input.substr(start, end - start)};
}

[[nodiscard]] float computeRms(std::span<const std::int16_t> samples) noexcept {
    if (samples.empty()) {
        return 0.0f;
    }
    double sumSquares = 0.0;
    for (const std::int16_t sample : samples) {
        const double normalized = static_cast<double>(sample) / 32768.0;
        sumSquares += normalized * normalized;
    }
    return static_cast<float>(std::sqrt(sumSquares / static_cast<double>(samples.size())));
}

} // namespace

PromptAmendmentController::PromptAmendmentController(std::uint32_t sampleRateHz,
                                                     std::size_t maxRecordingSeconds)
    : maxSamples(static_cast<std::size_t>(sampleRateHz) *
                 std::max<std::size_t>(1U, maxRecordingSeconds)) {}

void PromptAmendmentController::loadSavedAmendment(std::string_view text) {
    std::scoped_lock lock(mutex);
    savedAmendment = trimWhitespace(text);
    recordedSamples.clear();
    currentState = idleStateForSavedLocked();
}

PromptAmendmentState PromptAmendmentController::state() const noexcept {
    std::scoped_lock lock(mutex);
    return currentState;
}

bool PromptAmendmentController::isRecording() const noexcept {
    std::scoped_lock lock(mutex);
    return currentState == PromptAmendmentState::recording;
}

bool PromptAmendmentController::isProcessing() const noexcept {
    std::scoped_lock lock(mutex);
    return currentState == PromptAmendmentState::processing;
}

bool PromptAmendmentController::hasActiveAmendment() const noexcept {
    std::scoped_lock lock(mutex);
    return !savedAmendment.empty();
}

std::string PromptAmendmentController::currentAmendment() const {
    std::scoped_lock lock(mutex);
    return savedAmendment;
}

bool PromptAmendmentController::beginRecording() {
    std::scoped_lock lock(mutex);
    if (currentState == PromptAmendmentState::recording ||
        currentState == PromptAmendmentState::processing) {
        return false;
    }
    recordedSamples.clear();
    currentState = PromptAmendmentState::recording;
    return true;
}

bool PromptAmendmentController::pushAudioSamples(std::span<const std::int16_t> samples) {
    std::scoped_lock lock(mutex);
    if (currentState != PromptAmendmentState::recording) {
        return false;
    }
    if (recordedSamples.size() >= maxSamples) {
        return true;
    }
    const std::size_t remaining = maxSamples - recordedSamples.size();
    const std::size_t count = std::min(remaining, samples.size());
    recordedSamples.insert(recordedSamples.end(), samples.begin(),
                           samples.begin() + static_cast<std::ptrdiff_t>(count));
    return true;
}

bool PromptAmendmentController::abortRecording() {
    std::scoped_lock lock(mutex);
    if (currentState != PromptAmendmentState::recording) {
        return false;
    }
    recordedSamples.clear();
    currentState = idleStateForSavedLocked();
    return true;
}

std::expected<std::vector<std::int16_t>, std::string>
PromptAmendmentController::finishRecordingForProcessing() {
    std::scoped_lock lock(mutex);
    if (currentState != PromptAmendmentState::recording) {
        return std::unexpected(std::string{"Prompt recording is not active."});
    }

    std::vector<std::int16_t> captured = std::move(recordedSamples);
    recordedSamples.clear();

    if (captured.size() < minPromptSamples || computeRms(captured) < minPromptSpeechRms) {
        currentState = idleStateForSavedLocked();
        return std::unexpected(std::string{"Prompt recording was empty or silent."});
    }

    currentState = PromptAmendmentState::processing;
    return captured;
}

void PromptAmendmentController::completeProcessing(std::string_view processedAmendment) {
    std::scoped_lock lock(mutex);
    const std::string trimmed = trimWhitespace(processedAmendment);
    if (!trimmed.empty()) {
        savedAmendment = trimmed;
    }
    currentState = idleStateForSavedLocked();
}

void PromptAmendmentController::failProcessing() {
    std::scoped_lock lock(mutex);
    if (currentState == PromptAmendmentState::processing) {
        currentState = idleStateForSavedLocked();
    }
}

void PromptAmendmentController::setAmendment(std::string_view text) {
    std::scoped_lock lock(mutex);
    savedAmendment = trimWhitespace(text);
    if (currentState != PromptAmendmentState::recording &&
        currentState != PromptAmendmentState::processing) {
        currentState = idleStateForSavedLocked();
    }
}

void PromptAmendmentController::clearAmendment() {
    setAmendment({});
}

PromptAmendmentState PromptAmendmentController::idleStateForSavedLocked() const noexcept {
    return savedAmendment.empty() ? PromptAmendmentState::empty : PromptAmendmentState::active;
}

} // namespace mesharet::core
