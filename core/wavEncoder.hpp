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
