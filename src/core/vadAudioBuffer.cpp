// SPDX-FileCopyrightText: 2026 Jörg Kunze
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

#include "core/vadAudioBuffer.hpp"

#include <algorithm>
#include <cmath>

namespace mesharet::core {

namespace {

[[nodiscard]] float computeNormalizedRms(std::span<const std::int16_t> samples) {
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

VadAudioBuffer::VadAudioBuffer(VadConfig config)
    : vadConfig(config) {
    preRollCapacitySamples = std::max<std::size_t>(
        1, (static_cast<std::size_t>(vadConfig.sampleRateHz) * vadConfig.preRollMs) / 1000U);
    minSpeechSamples = std::max<std::size_t>(
        1,
        (static_cast<std::size_t>(vadConfig.sampleRateHz) * vadConfig.minSpeechDurationMs) / 1000U);
    maxUtteranceSamples = static_cast<std::size_t>(vadConfig.sampleRateHz) *
                          std::max<std::size_t>(1, vadConfig.maxUtteranceSeconds);
    preRollRing.resize(preRollCapacitySamples, 0);
}

void VadAudioBuffer::reset() {
    std::scoped_lock lock(mutex);
    clearPreRollLocked();
    utteranceSamples.clear();
    consecutiveActiveSamples = 0;
    typingGateUntilMs = 0;
    speechActive = false;
    hasNoiseFloorEstimate = false;
    noiseFloorRms = 0.0f;
    latestRms = 0.0f;
}

void VadAudioBuffer::discardUtterance() {
    std::scoped_lock lock(mutex);
    clearPreRollLocked();
    utteranceSamples.clear();
    consecutiveActiveSamples = 0;
    speechActive = false;
}

void VadAudioBuffer::notifyTypingActivity(std::uint64_t nowMs) {
    std::scoped_lock lock(mutex);
    if (!speechActive) {
        typingGateUntilMs = std::max(typingGateUntilMs, nowMs + vadConfig.typingGateMs);
        consecutiveActiveSamples = 0;
    }
}

bool VadAudioBuffer::pushSamples(std::span<const std::int16_t> samples, std::uint64_t nowMs) {
    if (samples.empty()) {
        return false;
    }

    const float rms = computeNormalizedRms(samples);

    std::scoped_lock lock(mutex);
    latestRms = rms;

    if (speechActive) {
        const std::size_t remainingCapacity = (utteranceSamples.size() < maxUtteranceSamples)
                                                  ? (maxUtteranceSamples - utteranceSamples.size())
                                                  : 0;
        const std::size_t toCopy = std::min(remainingCapacity, samples.size());
        if (toCopy > 0) {
            utteranceSamples.insert(utteranceSamples.end(), samples.begin(),
                                    samples.begin() + static_cast<std::ptrdiff_t>(toCopy));
        }
        return false;
    }

    appendToPreRollLocked(samples);

    if (nowMs < typingGateUntilMs) {
        consecutiveActiveSamples = 0;
        return false;
    }

    float effectiveThreshold = vadConfig.speechStartRmsThreshold;
    if (vadConfig.adaptiveNoiseFloor) {
        if (!hasNoiseFloorEstimate) {
            noiseFloorRms = std::min(rms, vadConfig.maxInitialNoiseFloorSeed);
            hasNoiseFloorEstimate = true;
        }
        effectiveThreshold = std::max(vadConfig.speechStartRmsThreshold,
                                      noiseFloorRms * vadConfig.noiseFloorMultiplier);
    }

    if (rms >= effectiveThreshold) {
        consecutiveActiveSamples += samples.size();
        if (consecutiveActiveSamples >= minSpeechSamples) {
            speechActive = true;
            utteranceSamples.clear();
            flushPreRollToUtteranceLocked();
            clearPreRollLocked();
            consecutiveActiveSamples = 0;
            return true;
        }
    } else {
        consecutiveActiveSamples = 0;
        if (vadConfig.adaptiveNoiseFloor) {
            const float alpha = (rms < noiseFloorRms) ? 0.15f : 0.04f;
            noiseFloorRms = ((1.0f - alpha) * noiseFloorRms) + (alpha * rms);
        }
    }

    return false;
}

bool VadAudioBuffer::hasSpeech() const {
    std::scoped_lock lock(mutex);
    return speechActive;
}

float VadAudioBuffer::lastRmsLevel() const {
    std::scoped_lock lock(mutex);
    return latestRms;
}

std::vector<std::int16_t> VadAudioBuffer::takeUtterance() {
    std::scoped_lock lock(mutex);
    std::vector<std::int16_t> extracted = std::move(utteranceSamples);
    utteranceSamples.clear();
    clearPreRollLocked();
    consecutiveActiveSamples = 0;
    speechActive = false;
    return extracted;
}

void VadAudioBuffer::appendToPreRollLocked(std::span<const std::int16_t> samples) {
    for (const std::int16_t sample : samples) {
        preRollRing[preRollWritePos] = sample;
        preRollWritePos = (preRollWritePos + 1U) % preRollCapacitySamples;
        if (preRollCount < preRollCapacitySamples) {
            ++preRollCount;
        }
    }
}

void VadAudioBuffer::flushPreRollToUtteranceLocked() {
    if (preRollCount == 0) {
        return;
    }

    utteranceSamples.reserve(std::min(maxUtteranceSamples, preRollCount + vadConfig.sampleRateHz));
    const std::size_t startPos =
        (preRollWritePos + preRollCapacitySamples - preRollCount) % preRollCapacitySamples;

    for (std::size_t index = 0; index < preRollCount; ++index) {
        if (utteranceSamples.size() >= maxUtteranceSamples) {
            break;
        }
        utteranceSamples.push_back(preRollRing[(startPos + index) % preRollCapacitySamples]);
    }
}

void VadAudioBuffer::clearPreRollLocked() {
    preRollWritePos = 0;
    preRollCount = 0;
}

} // namespace mesharet::core
