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
