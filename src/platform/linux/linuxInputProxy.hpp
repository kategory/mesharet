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

#include "core/interactionModel.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mesharet::platform {

struct LinuxInputCallbacks {
    std::function<bool(core::ControlKey)> shouldSwallowControlKey;
    std::function<void(core::ControlKey)> onControlKey;
    std::function<void()> onToggleHotkey;
    std::function<void(char)> onReservedAltLetter;
    std::function<void()> onTypingActivity;
    std::function<void()> onMouseButtonPressed;
};

// Compositor-independent Linux input engine built on kernel evdev + /dev/uinput.
// - Stage 0 (Idle): never grabs any physical keyboard; optional passive Ctrl+Shift+H watch when
//   no desktop shell bridge handles the global hotkey.
// - Stage 1 (Listening): grabs physical keyboards via EVIOCGRAB, transparently forwards every
//   unswallowed event to a virtual /dev/uinput keyboard, intercepts active control keys and
//   reserved Left Alt + A..Z chords, and passively observes mouse clicks without ever grabbing
//   pointer devices.
class LinuxInputProxy {
public:
    LinuxInputProxy() = default;
    ~LinuxInputProxy();

    LinuxInputProxy(const LinuxInputProxy&) = delete;
    LinuxInputProxy& operator=(const LinuxInputProxy&) = delete;
    LinuxInputProxy(LinuxInputProxy&&) = delete;
    LinuxInputProxy& operator=(LinuxInputProxy&&) = delete;

    // Verifies /dev/uinput and /dev/input/event* permissions and creates the virtual uinput
    // keyboard device once so Wayland/libinput initializes its keymap before Stage 1 begins.
    [[nodiscard]] std::expected<void, std::string> initialize(LinuxInputCallbacks callbacks);
    void shutdown();

    void setPassiveHotkeyEnabled(bool enabled);

    [[nodiscard]] std::expected<void, std::string> startStage1();
    void stopStage1();
    [[nodiscard]] bool isStage1Active() const noexcept;

    [[nodiscard]] std::expected<void, std::string> sendCellEditOpener();
    [[nodiscard]] std::expected<void, std::string> sendPasteShortcut(bool useCtrlShiftV,
                                                                     bool eraseCellOpener = false);
    [[nodiscard]] std::expected<void, std::string> sendFollowUpKey(core::FollowUpKey followUpKey);

private:
    struct InputDevice {
        int fd{-1};
        std::string path;
        std::string name;
        bool isKeyboard{false};
        bool isPointer{false};
        bool grabbed{false};
    };

    struct ModifierState {
        bool leftCtrl{false};
        bool rightCtrl{false};
        bool leftShift{false};
        bool rightShift{false};
        bool leftAlt{false};
        bool rightAlt{false};
        bool leftMeta{false};
        bool rightMeta{false};

        [[nodiscard]] bool ctrl() const noexcept {
            return leftCtrl || rightCtrl;
        }
        [[nodiscard]] bool shift() const noexcept {
            return leftShift || rightShift;
        }
        [[nodiscard]] bool alt() const noexcept {
            return leftAlt || rightAlt;
        }
        [[nodiscard]] bool meta() const noexcept {
            return leftMeta || rightMeta;
        }
    };

    static constexpr std::size_t keyTableSize = 768;

    LinuxInputCallbacks inputCallbacks;
    int uinputFd{-1};
    int wakeupEventFd{-1};
    std::mutex uinputMutex;

    std::atomic<bool> initialized{false};
    std::atomic<bool> passiveHotkeyEnabled{false};
    std::atomic<bool> stage1Running{false};
    std::atomic<bool> passiveRunning{false};

    std::thread stage1Thread;
    std::thread passiveThread;
    int passiveWakeupFd{-1};

    std::array<bool, keyTableSize> forwardedKeysDown{};

    [[nodiscard]] std::expected<void, std::string> createVirtualKeyboard();
    void destroyVirtualKeyboard();

    void emitKeyEventLocked(std::uint16_t type, std::uint16_t code, std::int32_t value);
    void emitKeyAndSync(std::uint16_t code, std::int32_t value);
    void emitTapKeyLocked(std::uint16_t code);
    void releaseForwardedModifiersLocked();
    void releaseAllForwardedKeys();

    void startPassiveWatcher();
    void stopPassiveWatcher();
    void passiveWatcherLoop();

    void stage1Loop(std::vector<InputDevice> devices);
    static void closeDevices(std::vector<InputDevice>& devices);
    [[nodiscard]] static std::vector<InputDevice> discoverDevices(bool includePointers);
};

} // namespace mesharet::platform
