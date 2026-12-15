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

#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

namespace mesharet::core {

struct VadConfig {
    std::uint32_t sampleRateHz{16000};
    std::size_t preRollMs{450};
    float speechStartRmsThreshold{0.015f};
    bool adaptiveNoiseFloor{true};
    float noiseFloorMultiplier{2.0f};
    float maxInitialNoiseFloorSeed{0.06f};
    std::size_t minSpeechDurationMs{40};
    std::size_t typingGateMs{300};
    std::size_t maxUtteranceSeconds{180};
};

// Thread-safe RAM audio buffer with pre-roll ring buffer, RMS energy VAD, and typing-click gate.
class VadAudioBuffer {
public:
    explicit VadAudioBuffer(VadConfig config = {});

    void reset();
    void discardUtterance();
    void notifyTypingActivity(std::uint64_t nowMs);

    // Pushes captured PCM16 mono samples. Returns true on the rising edge when hasSpeech becomes
    // true so the platform layer can immediately notify the UI/controller.
    [[nodiscard]] bool pushSamples(std::span<const std::int16_t> samples, std::uint64_t nowMs);

    [[nodiscard]] bool hasSpeech() const;
    [[nodiscard]] float lastRmsLevel() const;
    [[nodiscard]] std::vector<std::int16_t> takeUtterance();

private:
    VadConfig vadConfig;
    std::size_t preRollCapacitySamples{0};
    std::size_t minSpeechSamples{0};
    std::size_t maxUtteranceSamples{0};

    mutable std::mutex mutex;
    std::vector<std::int16_t> preRollRing;
    std::size_t preRollWritePos{0};
    std::size_t preRollCount{0};

    std::vector<std::int16_t> utteranceSamples;
    std::size_t consecutiveActiveSamples{0};
    std::uint64_t typingGateUntilMs{0};
    bool speechActive{false};
    bool hasNoiseFloorEstimate{false};
    float noiseFloorRms{0.0f};
    float latestRms{0.0f};

    void appendToPreRollLocked(std::span<const std::int16_t> samples);
    void flushPreRollToUtteranceLocked();
    void clearPreRollLocked();
};

} // namespace mesharet::core
