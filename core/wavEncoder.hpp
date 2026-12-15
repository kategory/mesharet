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
#include <span>
#include <vector>

namespace mesharet::core {

constexpr std::uint32_t defaultAudioSampleRateHz = 16000;
constexpr std::uint16_t defaultAudioChannels = 1;

// Encodes mono/multi-channel signed 16-bit PCM samples into a standard RIFF/WAVE buffer in RAM.
[[nodiscard]] std::vector<std::byte>
encodePcm16ToWav(std::span<const std::int16_t> samples,
                 std::uint32_t sampleRateHz = defaultAudioSampleRateHz,
                 std::uint16_t channels = defaultAudioChannels);

} // namespace mesharet::core
