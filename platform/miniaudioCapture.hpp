#pragma once

#include "platform/audioCapture.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

namespace mesharet::platform {

class MiniaudioCapture final : public IAudioCapture {
public:
    MiniaudioCapture(std::uint32_t sampleRateHz, std::uint16_t channels);
    ~MiniaudioCapture() override;

    MiniaudioCapture(const MiniaudioCapture&) = delete;
    MiniaudioCapture& operator=(const MiniaudioCapture&) = delete;
    MiniaudioCapture(MiniaudioCapture&&) = delete;
    MiniaudioCapture& operator=(MiniaudioCapture&&) = delete;

    [[nodiscard]] std::expected<void, std::string> start(AudioSamplesCallback onSamples) override;
    void stop() override;
    [[nodiscard]] bool isCapturing() const noexcept override;
    [[nodiscard]] std::uint32_t sampleRateHz() const noexcept override;
    [[nodiscard]] std::uint16_t channels() const noexcept override;

private:
    struct Impl;

    std::uint32_t captureSampleRateHz;
    std::uint16_t captureChannels;
    std::unique_ptr<Impl> impl;
    std::mutex callbackMutex;
    AudioSamplesCallback sampleCallback;
    std::atomic<bool> capturing{false};

    void handleAudioFrames(const std::int16_t* frames, std::uint32_t frameCount);
};

} // namespace mesharet::platform
