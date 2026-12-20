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

#include "platform/miniaudioCapture.hpp"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <memory>
#include <string>
#include <utility>

namespace mesharet::platform {

struct MiniaudioCapture::Impl {
    ma_device device{};
    bool deviceInitialized{false};

    static void dataCallback(ma_device* device, void* /*output*/, const void* input,
                             ma_uint32 frameCount) {
        if (device == nullptr || input == nullptr || frameCount == 0) {
            return;
        }
        auto* self = static_cast<MiniaudioCapture*>(device->pUserData);
        if (self != nullptr) {
            self->handleAudioFrames(static_cast<const std::int16_t*>(input), frameCount);
        }
    }
};

MiniaudioCapture::MiniaudioCapture(std::uint32_t sampleRateHz, std::uint16_t channels)
    : captureSampleRateHz(sampleRateHz),
      captureChannels(channels),
      impl(std::make_unique<Impl>()) {}

MiniaudioCapture::~MiniaudioCapture() {
    stop();
}

std::expected<void, std::string> MiniaudioCapture::start(AudioSamplesCallback onSamples) {
    stop();

    {
        std::scoped_lock lock(callbackMutex);
        sampleCallback = std::move(onSamples);
    }

    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_capture);
    deviceConfig.capture.format = ma_format_s16;
    deviceConfig.capture.channels = captureChannels;
    deviceConfig.sampleRate = captureSampleRateHz;
    deviceConfig.periodSizeInMilliseconds = 20;
    deviceConfig.dataCallback = &Impl::dataCallback;
    deviceConfig.pUserData = this;

    const ma_result initResult = ma_device_init(nullptr, &deviceConfig, &impl->device);
    if (initResult != MA_SUCCESS) {
        return std::unexpected(std::string{"Failed to initialize microphone capture device ("} +
                               ma_result_description(initResult) + ").");
    }
    impl->deviceInitialized = true;

    const ma_result startResult = ma_device_start(&impl->device);
    if (startResult != MA_SUCCESS) {
        ma_device_uninit(&impl->device);
        impl->deviceInitialized = false;
        return std::unexpected(std::string{"Failed to start microphone capture ("} +
                               ma_result_description(startResult) + ").");
    }

    capturing.store(true, std::memory_order_release);
    return {};
}

void MiniaudioCapture::stop() {
    capturing.store(false, std::memory_order_release);
    if (impl != nullptr && impl->deviceInitialized) {
        ma_device_uninit(&impl->device);
        impl->deviceInitialized = false;
    }

    std::scoped_lock lock(callbackMutex);
    sampleCallback = nullptr;
}

bool MiniaudioCapture::isCapturing() const noexcept {
    return capturing.load(std::memory_order_acquire);
}

std::uint32_t MiniaudioCapture::sampleRateHz() const noexcept {
    return captureSampleRateHz;
}

std::uint16_t MiniaudioCapture::channels() const noexcept {
    return captureChannels;
}

void MiniaudioCapture::handleAudioFrames(const std::int16_t* frames, std::uint32_t frameCount) {
    if (!capturing.load(std::memory_order_acquire)) {
        return;
    }

    const std::size_t totalSamples =
        static_cast<std::size_t>(frameCount) * static_cast<std::size_t>(captureChannels);
    const std::span<const std::int16_t> sampleSpan(frames, totalSamples);

    std::scoped_lock lock(callbackMutex);
    if (sampleCallback) {
        sampleCallback(sampleSpan);
    }
}

std::unique_ptr<IAudioCapture> createAudioCapture(std::uint32_t sampleRateHz,
                                                  std::uint16_t channels) {
    return std::make_unique<MiniaudioCapture>(sampleRateHz, channels);
}

} // namespace mesharet::platform
