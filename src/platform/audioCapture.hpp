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

#include "core/wavEncoder.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace mesharet::platform {

using AudioSamplesCallback = std::function<void(std::span<const std::int16_t>)>;

// Cross-platform microphone capture interface delivering signed 16-bit PCM frames in RAM.
class IAudioCapture {
public:
    virtual ~IAudioCapture() = default;

    [[nodiscard]] virtual std::expected<void, std::string>
    start(AudioSamplesCallback onSamples) = 0;
    virtual void stop() = 0;
    [[nodiscard]] virtual bool isCapturing() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t sampleRateHz() const noexcept = 0;
    [[nodiscard]] virtual std::uint16_t channels() const noexcept = 0;
};

[[nodiscard]] std::unique_ptr<IAudioCapture>
createAudioCapture(std::uint32_t sampleRateHz = core::defaultAudioSampleRateHz,
                   std::uint16_t channels = core::defaultAudioChannels);

} // namespace mesharet::platform
