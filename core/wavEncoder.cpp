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

#include "core/wavEncoder.hpp"

#include <cstring>

namespace mesharet::core {

namespace {

void appendUint16Le(std::vector<std::byte>& out, std::uint16_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
}

void appendUint32Le(std::vector<std::byte>& out, std::uint32_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::byte>((value >> 24U) & 0xFFU));
}

void appendAsciiTag(std::vector<std::byte>& out, const char (&tag)[5]) {
    for (std::size_t index = 0; index < 4; ++index) {
        out.push_back(static_cast<std::byte>(tag[index]));
    }
}

} // namespace

std::vector<std::byte> encodePcm16ToWav(std::span<const std::int16_t> samples,
                                        std::uint32_t sampleRateHz, std::uint16_t channels) {
    constexpr std::uint16_t audioFormatPcm = 1;
    constexpr std::uint16_t bitsPerSample = 16;
    constexpr std::uint32_t fmtChunkSize = 16;
    constexpr std::size_t headerSizeBytes = 44;

    const std::uint16_t blockAlign =
        static_cast<std::uint16_t>(channels * (bitsPerSample / 8U));
    const std::uint32_t byteRate = sampleRateHz * static_cast<std::uint32_t>(blockAlign);
    const std::uint32_t dataSizeBytes =
        static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    const std::uint32_t riffChunkSize = 36U + dataSizeBytes;

    std::vector<std::byte> wav;
    wav.reserve(headerSizeBytes + dataSizeBytes);

    appendAsciiTag(wav, "RIFF");
    appendUint32Le(wav, riffChunkSize);
    appendAsciiTag(wav, "WAVE");

    appendAsciiTag(wav, "fmt ");
    appendUint32Le(wav, fmtChunkSize);
    appendUint16Le(wav, audioFormatPcm);
    appendUint16Le(wav, channels);
    appendUint32Le(wav, sampleRateHz);
    appendUint32Le(wav, byteRate);
    appendUint16Le(wav, blockAlign);
    appendUint16Le(wav, bitsPerSample);

    appendAsciiTag(wav, "data");
    appendUint32Le(wav, dataSizeBytes);

    if (!samples.empty()) {
        const std::size_t oldSize = wav.size();
        wav.resize(oldSize + dataSizeBytes);
        std::memcpy(wav.data() + oldSize, samples.data(), dataSizeBytes);
    }

    return wav;
}

} // namespace mesharet::core
