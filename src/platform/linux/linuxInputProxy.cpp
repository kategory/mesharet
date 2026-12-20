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

#include "platform/linux/linuxInputProxy.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace mesharet::platform {

namespace {

constexpr const char* virtualKeyboardName = "mesharet-virtual-keyboard";
constexpr std::uint16_t virtualVendorId = 0x4B54;  // "KT"
constexpr std::uint16_t virtualProductId = 0x4D53; // "MS"

constexpr std::string_view permissionSetupHint =
    "Linux input permissions are missing for /dev/uinput or /dev/input/event*.\n"
    "Run once as root:\n"
    "  sudo ./src/platform/linux/scripts/setupLinuxPermissions.sh\n"
    "Then log out and log back in so the 'input' group takes effect (see docs/linuxSetup.md).";

template <std::size_t BitArrayBytes>
[[nodiscard]] bool testBit(const std::array<unsigned char, BitArrayBytes>& bits,
                           std::size_t bitIndex) noexcept {
    const std::size_t byteIndex = bitIndex / 8U;
    if (byteIndex >= bits.size()) {
        return false;
    }
    return (bits[byteIndex] & static_cast<unsigned char>(1U << (bitIndex % 8U))) != 0U;
}

[[nodiscard]] bool isModifierKeyCode(std::uint16_t code) noexcept {
    switch (code) {
        case KEY_LEFTCTRL:
        case KEY_RIGHTCTRL:
        case KEY_LEFTSHIFT:
        case KEY_RIGHTSHIFT:
        case KEY_LEFTALT:
        case KEY_RIGHTALT:
        case KEY_LEFTMETA:
        case KEY_RIGHTMETA:
        case KEY_CAPSLOCK:
        case KEY_NUMLOCK:
        case KEY_SCROLLLOCK:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] std::optional<char> mapLetterKeyCode(std::uint16_t code) noexcept {
    switch (code) {
        case KEY_A:
            return 'a';
        case KEY_B:
            return 'b';
        case KEY_C:
            return 'c';
        case KEY_D:
            return 'd';
        case KEY_E:
            return 'e';
        case KEY_F:
            return 'f';
        case KEY_G:
            return 'g';
        case KEY_H:
            return 'h';
        case KEY_I:
            return 'i';
        case KEY_J:
            return 'j';
        case KEY_K:
            return 'k';
        case KEY_L:
            return 'l';
        case KEY_M:
            return 'm';
        case KEY_N:
            return 'n';
        case KEY_O:
            return 'o';
        case KEY_P:
            return 'p';
        case KEY_Q:
            return 'q';
        case KEY_R:
            return 'r';
        case KEY_S:
            return 's';
        case KEY_T:
            return 't';
        case KEY_U:
            return 'u';
        case KEY_V:
            return 'v';
        case KEY_W:
            return 'w';
        case KEY_X:
            return 'x';
        case KEY_Y:
            return 'y';
        case KEY_Z:
            return 'z';
        default:
            return std::nullopt;
    }
}

[[nodiscard]] std::optional<core::ControlKey> mapEvdevToControlKey(std::uint16_t code,
                                                                   bool ctrlDown, bool altDown,
                                                                   bool metaDown,
                                                                   bool shiftDown) noexcept {
    if (ctrlDown || altDown || metaDown) {
        return std::nullopt;
    }

    if (code == KEY_ENTER || code == KEY_KPENTER) {
        return shiftDown ? core::ControlKey::shiftEnter : core::ControlKey::enter;
    }

    if (shiftDown) {
        return std::nullopt;
    }

    switch (code) {
        case KEY_SPACE:
            return core::ControlKey::space;
        case KEY_TAB:
            return core::ControlKey::tab;
        case KEY_BACKSPACE:
            return core::ControlKey::backspace;
        case KEY_UP:
            return core::ControlKey::arrowUp;
        case KEY_DOWN:
            return core::ControlKey::arrowDown;
        case KEY_LEFT:
            return core::ControlKey::arrowLeft;
        case KEY_RIGHT:
            return core::ControlKey::arrowRight;
        case KEY_ESC:
            return core::ControlKey::escape;
        default:
            return std::nullopt;
    }
}

[[nodiscard]] bool anyKeyPressedOnDevice(int fd) {
    std::array<unsigned char, (KEY_MAX / 8) + 1> keyState{};
    if (ioctl(fd, EVIOCGKEY(static_cast<int>(keyState.size())), keyState.data()) < 0) {
        return false;
    }
    for (const unsigned char byte : keyState) {
        if (byte != 0U) {
            return true;
        }
    }
    return false;
}

void waitForKeysReleased(const std::vector<int>& keyboardFds) {
    if (keyboardFds.empty()) {
        return;
    }

    constexpr int maxWaitMs = 350;
    constexpr int pollStepMs = 5;
    for (int waited = 0; waited < maxWaitMs; waited += pollStepMs) {
        bool anyHeld = false;
        for (const int fd : keyboardFds) {
            if (anyKeyPressedOnDevice(fd)) {
                anyHeld = true;
                break;
            }
        }
        if (!anyHeld) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(pollStepMs));
    }
}

void signalEventFd(int fd) noexcept {
    if (fd < 0) {
        return;
    }
    const std::uint64_t one = 1;
    (void)write(fd, &one, sizeof(one));
}

void drainEventFd(int fd) noexcept {
    if (fd < 0) {
        return;
    }
    std::uint64_t value = 0;
    while (read(fd, &value, sizeof(value)) > 0) {
    }
}

} // namespace

LinuxInputProxy::~LinuxInputProxy() {
    shutdown();
}

std::expected<void, std::string> LinuxInputProxy::initialize(LinuxInputCallbacks callbacks) {
    shutdown();
    inputCallbacks = std::move(callbacks);

    const auto devices = discoverDevices(false);
    bool foundKeyboard = false;
    for (const auto& device : devices) {
        if (device.isKeyboard) {
            foundKeyboard = true;
            break;
        }
    }
    {
        auto toClose = devices;
        closeDevices(toClose);
    }

    if (!foundKeyboard) {
        return std::unexpected(std::string{permissionSetupHint});
    }

    if (const auto uinputResult = createVirtualKeyboard(); !uinputResult) {
        return std::unexpected(uinputResult.error());
    }

    wakeupEventFd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    passiveWakeupFd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wakeupEventFd < 0 || passiveWakeupFd < 0) {
        shutdown();
        return std::unexpected(std::string{"Failed to create Linux input wakeup eventfd."});
    }

    initialized.store(true, std::memory_order_release);
    if (passiveHotkeyEnabled.load(std::memory_order_acquire)) {
        startPassiveWatcher();
    }

    return {};
}

void LinuxInputProxy::shutdown() {
    stopStage1();
    stopPassiveWatcher();
    initialized.store(false, std::memory_order_release);

    if (wakeupEventFd >= 0) {
        close(wakeupEventFd);
        wakeupEventFd = -1;
    }
    if (passiveWakeupFd >= 0) {
        close(passiveWakeupFd);
        passiveWakeupFd = -1;
    }
    destroyVirtualKeyboard();
}

void LinuxInputProxy::setPassiveHotkeyEnabled(bool enabled) {
    passiveHotkeyEnabled.store(enabled, std::memory_order_release);
    if (!initialized.load(std::memory_order_acquire)) {
        return;
    }

    if (enabled && !stage1Running.load(std::memory_order_acquire)) {
        startPassiveWatcher();
    } else if (!enabled) {
        stopPassiveWatcher();
    }
}

std::expected<void, std::string> LinuxInputProxy::startStage1() {
    if (!initialized.load(std::memory_order_acquire)) {
        return std::unexpected(std::string{"Linux input proxy is not initialized."});
    }
    if (stage1Running.load(std::memory_order_acquire)) {
        return {};
    }

    stopPassiveWatcher();

    std::vector<InputDevice> devices = discoverDevices(true);
    std::vector<int> keyboardFds;
    for (const auto& device : devices) {
        if (device.isKeyboard) {
            keyboardFds.push_back(device.fd);
        }
    }

    if (keyboardFds.empty()) {
        closeDevices(devices);
        return std::unexpected(std::string{permissionSetupHint});
    }

    // Wait briefly until the user lifts Ctrl+Shift+H (or any other held keys) so libinput/Mutter
    // never misses a key-up event when EVIOCGRAB activates.
    waitForKeysReleased(keyboardFds);

    bool grabbedAnyKeyboard = false;
    for (auto& device : devices) {
        if (!device.isKeyboard) {
            continue;
        }
        if (ioctl(device.fd, EVIOCGRAB, 1) == 0) {
            device.grabbed = true;
            grabbedAnyKeyboard = true;
        }
    }

    if (!grabbedAnyKeyboard) {
        closeDevices(devices);
        return std::unexpected(
            std::string{"Failed to acquire EVIOCGRAB on physical keyboard devices."});
    }

    drainEventFd(wakeupEventFd);
    forwardedKeysDown.fill(false);
    stage1Running.store(true, std::memory_order_release);
    stage1Thread = std::thread(&LinuxInputProxy::stage1Loop, this, std::move(devices));
    return {};
}

void LinuxInputProxy::stopStage1() {
    if (stage1Running.exchange(false, std::memory_order_acq_rel)) {
        signalEventFd(wakeupEventFd);
    }
    if (stage1Thread.joinable()) {
        stage1Thread.join();
    }
    releaseAllForwardedKeys();

    if (initialized.load(std::memory_order_acquire) &&
        passiveHotkeyEnabled.load(std::memory_order_acquire)) {
        startPassiveWatcher();
    }
}

bool LinuxInputProxy::isStage1Active() const noexcept {
    return stage1Running.load(std::memory_order_acquire);
}

std::expected<void, std::string> LinuxInputProxy::sendCellEditOpener() {
    if (uinputFd < 0) {
        return std::unexpected(std::string{"Virtual uinput keyboard is not available."});
    }

    // Tap a layout-safe printable key ('1' on QWERTY/QWERTZ, '&' on AZERTY) so spreadsheet apps
    // (Google Sheets, LibreOffice Calc, Excel) enter active cell-edit mode before Ctrl+V.
    // The temporary character is immediately removed by Backspace right before pasting.
    std::scoped_lock lock(uinputMutex);
    releaseForwardedModifiersLocked();
    emitTapKeyLocked(KEY_1);
    return {};
}

std::expected<void, std::string> LinuxInputProxy::sendPasteShortcut(bool useCtrlShiftV,
                                                                    bool eraseCellOpener) {
    if (uinputFd < 0) {
        return std::unexpected(std::string{"Virtual uinput keyboard is not available."});
    }

    std::scoped_lock lock(uinputMutex);
    releaseForwardedModifiersLocked();

    if (eraseCellOpener) {
        emitTapKeyLocked(KEY_BACKSPACE);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    emitKeyEventLocked(EV_KEY, KEY_LEFTCTRL, 1);
    if (useCtrlShiftV) {
        emitKeyEventLocked(EV_KEY, KEY_LEFTSHIFT, 1);
    }
    emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(6));

    emitKeyEventLocked(EV_KEY, KEY_V, 1);
    emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(6));

    emitKeyEventLocked(EV_KEY, KEY_V, 0);
    emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(4));

    if (useCtrlShiftV) {
        emitKeyEventLocked(EV_KEY, KEY_LEFTSHIFT, 0);
    }
    emitKeyEventLocked(EV_KEY, KEY_LEFTCTRL, 0);
    emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);

    return {};
}

std::expected<void, std::string> LinuxInputProxy::sendFollowUpKey(core::FollowUpKey followUpKey) {
    if (followUpKey == core::FollowUpKey::none) {
        return {};
    }
    if (uinputFd < 0) {
        return std::unexpected(std::string{"Virtual uinput keyboard is not available."});
    }

    std::scoped_lock lock(uinputMutex);
    switch (followUpKey) {
        case core::FollowUpKey::none:
            return {};
        case core::FollowUpKey::enter:
            releaseForwardedModifiersLocked();
            emitTapKeyLocked(KEY_ENTER);
            return {};
        case core::FollowUpKey::tab:
            releaseForwardedModifiersLocked();
            emitTapKeyLocked(KEY_TAB);
            return {};
        case core::FollowUpKey::shiftEnter:
            releaseForwardedModifiersLocked();
            emitKeyEventLocked(EV_KEY, KEY_LEFTSHIFT, 1);
            emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            emitTapKeyLocked(KEY_ENTER);
            emitKeyEventLocked(EV_KEY, KEY_LEFTSHIFT, 0);
            emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
            return {};
        case core::FollowUpKey::arrowUp:
            releaseForwardedModifiersLocked();
            emitTapKeyLocked(KEY_UP);
            return {};
        case core::FollowUpKey::arrowDown:
            releaseForwardedModifiersLocked();
            emitTapKeyLocked(KEY_DOWN);
            return {};
        case core::FollowUpKey::arrowLeft:
            releaseForwardedModifiersLocked();
            emitTapKeyLocked(KEY_LEFT);
            return {};
        case core::FollowUpKey::arrowRight:
            releaseForwardedModifiersLocked();
            emitTapKeyLocked(KEY_RIGHT);
            return {};
    }

    return {};
}

std::expected<void, std::string> LinuxInputProxy::createVirtualKeyboard() {
    uinputFd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (uinputFd < 0) {
        if (errno == EACCES || errno == EPERM || errno == ENOENT) {
            return std::unexpected(std::string{permissionSetupHint});
        }
        return std::unexpected(std::string{"Failed to open /dev/uinput: "} + std::strerror(errno));
    }

    if (ioctl(uinputFd, UI_SET_EVBIT, EV_KEY) < 0 || ioctl(uinputFd, UI_SET_EVBIT, EV_SYN) < 0 ||
        ioctl(uinputFd, UI_SET_EVBIT, EV_REP) < 0) {
        destroyVirtualKeyboard();
        return std::unexpected(std::string{"Failed to configure /dev/uinput event types."});
    }

    // Register standard keyboard, navigation, function, and media keycodes (excluding mouse
    // button range 0x110..0x15f so libinput classifies this strictly as a keyboard).
    for (int keyCode = 1; keyCode < 0x100; ++keyCode) {
        (void)ioctl(uinputFd, UI_SET_KEYBIT, keyCode);
    }
    for (int keyCode = 0x160; keyCode <= 0x2FF && keyCode <= KEY_MAX; ++keyCode) {
        (void)ioctl(uinputFd, UI_SET_KEYBIT, keyCode);
    }

    uinput_setup setup{};
    std::strncpy(setup.name, virtualKeyboardName, UINPUT_MAX_NAME_SIZE - 1);
    setup.id.bustype = BUS_VIRTUAL;
    setup.id.vendor = virtualVendorId;
    setup.id.product = virtualProductId;
    setup.id.version = 1;

    if (ioctl(uinputFd, UI_DEV_SETUP, &setup) < 0 || ioctl(uinputFd, UI_DEV_CREATE) < 0) {
        destroyVirtualKeyboard();
        return std::unexpected(std::string{"Failed to create virtual uinput keyboard device."});
    }

    // Allow udev/libinput a brief moment to register the virtual keyboard cleanly.
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    return {};
}

void LinuxInputProxy::destroyVirtualKeyboard() {
    std::scoped_lock lock(uinputMutex);
    if (uinputFd >= 0) {
        (void)ioctl(uinputFd, UI_DEV_DESTROY);
        close(uinputFd);
        uinputFd = -1;
    }
}

void LinuxInputProxy::emitKeyEventLocked(std::uint16_t type, std::uint16_t code,
                                         std::int32_t value) {
    if (uinputFd < 0) {
        return;
    }
    input_event ev{};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    (void)write(uinputFd, &ev, sizeof(ev));
}

void LinuxInputProxy::emitKeyAndSync(std::uint16_t code, std::int32_t value) {
    std::scoped_lock lock(uinputMutex);
    if (code < forwardedKeysDown.size()) {
        if (value == 1 || value == 2) {
            forwardedKeysDown[code] = true;
        } else if (value == 0) {
            forwardedKeysDown[code] = false;
        }
    }
    emitKeyEventLocked(EV_KEY, code, value);
    emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
}

void LinuxInputProxy::emitTapKeyLocked(std::uint16_t code) {
    emitKeyEventLocked(EV_KEY, code, 1);
    emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(4));
    emitKeyEventLocked(EV_KEY, code, 0);
    emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
}

void LinuxInputProxy::releaseForwardedModifiersLocked() {
    constexpr std::array<std::uint16_t, 6> modifiers{
        KEY_LEFTSHIFT, KEY_RIGHTSHIFT, KEY_LEFTALT, KEY_RIGHTALT, KEY_LEFTMETA, KEY_RIGHTMETA,
    };
    bool releasedAny = false;
    for (const std::uint16_t mod : modifiers) {
        if (mod < forwardedKeysDown.size() && forwardedKeysDown[mod]) {
            forwardedKeysDown[mod] = false;
            emitKeyEventLocked(EV_KEY, mod, 0);
            releasedAny = true;
        }
    }
    if (releasedAny) {
        emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void LinuxInputProxy::releaseAllForwardedKeys() {
    std::scoped_lock lock(uinputMutex);
    bool releasedAny = false;
    for (std::size_t code = 0; code < forwardedKeysDown.size(); ++code) {
        if (forwardedKeysDown[code]) {
            forwardedKeysDown[code] = false;
            emitKeyEventLocked(EV_KEY, static_cast<std::uint16_t>(code), 0);
            releasedAny = true;
        }
    }
    if (releasedAny) {
        emitKeyEventLocked(EV_SYN, SYN_REPORT, 0);
    }
}

void LinuxInputProxy::startPassiveWatcher() {
    if (passiveRunning.load(std::memory_order_acquire) || passiveWakeupFd < 0) {
        return;
    }
    drainEventFd(passiveWakeupFd);
    passiveRunning.store(true, std::memory_order_release);
    passiveThread = std::thread(&LinuxInputProxy::passiveWatcherLoop, this);
}

void LinuxInputProxy::stopPassiveWatcher() {
    if (passiveRunning.exchange(false, std::memory_order_acq_rel)) {
        signalEventFd(passiveWakeupFd);
    }
    if (passiveThread.joinable()) {
        passiveThread.join();
    }
}

void LinuxInputProxy::passiveWatcherLoop() {
    std::vector<InputDevice> devices = discoverDevices(false);
    std::vector<pollfd> pollFds;
    pollFds.reserve(devices.size() + 1);
    pollFds.push_back(pollfd{.fd = passiveWakeupFd, .events = POLLIN, .revents = 0});
    for (const auto& device : devices) {
        if (device.isKeyboard) {
            pollFds.push_back(pollfd{.fd = device.fd, .events = POLLIN, .revents = 0});
        }
    }

    ModifierState mods{};
    while (passiveRunning.load(std::memory_order_acquire)) {
        const int ready = poll(pollFds.data(), static_cast<nfds_t>(pollFds.size()), 250);
        if (ready <= 0) {
            continue;
        }
        if ((pollFds[0].revents & POLLIN) != 0) {
            drainEventFd(passiveWakeupFd);
            break;
        }

        for (std::size_t index = 1; index < pollFds.size(); ++index) {
            if ((pollFds[index].revents & POLLIN) == 0) {
                continue;
            }
            input_event ev{};
            while (read(pollFds[index].fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
                if (ev.type != EV_KEY) {
                    continue;
                }
                const bool down = (ev.value != 0);
                switch (ev.code) {
                    case KEY_LEFTCTRL:
                        mods.leftCtrl = down;
                        break;
                    case KEY_RIGHTCTRL:
                        mods.rightCtrl = down;
                        break;
                    case KEY_LEFTSHIFT:
                        mods.leftShift = down;
                        break;
                    case KEY_RIGHTSHIFT:
                        mods.rightShift = down;
                        break;
                    case KEY_LEFTALT:
                        mods.leftAlt = down;
                        break;
                    case KEY_RIGHTALT:
                        mods.rightAlt = down;
                        break;
                    case KEY_LEFTMETA:
                        mods.leftMeta = down;
                        break;
                    case KEY_RIGHTMETA:
                        mods.rightMeta = down;
                        break;
                    default:
                        break;
                }

                if (ev.value == 1 && ev.code == KEY_H && mods.ctrl() && mods.shift() &&
                    !mods.alt() && !mods.meta()) {
                    if (inputCallbacks.onToggleHotkey) {
                        inputCallbacks.onToggleHotkey();
                    }
                }
            }
        }
    }

    closeDevices(devices);
}

void LinuxInputProxy::stage1Loop(std::vector<InputDevice> devices) {
    std::vector<pollfd> pollFds;
    std::vector<std::size_t> deviceIndices;
    pollFds.reserve(devices.size() + 1);
    deviceIndices.reserve(devices.size());

    pollFds.push_back(pollfd{.fd = wakeupEventFd, .events = POLLIN, .revents = 0});
    for (std::size_t index = 0; index < devices.size(); ++index) {
        if (devices[index].isKeyboard && !devices[index].grabbed) {
            continue;
        }
        pollFds.push_back(pollfd{.fd = devices[index].fd, .events = POLLIN, .revents = 0});
        deviceIndices.push_back(index);
    }

    ModifierState mods{};
    std::array<bool, keyTableSize> swallowedKeys{};
    bool altLetterSwallowedInChord = false;

    while (stage1Running.load(std::memory_order_acquire)) {
        const int ready = poll(pollFds.data(), static_cast<nfds_t>(pollFds.size()), 250);
        if (ready <= 0) {
            continue;
        }
        if ((pollFds[0].revents & POLLIN) != 0) {
            drainEventFd(wakeupEventFd);
            break;
        }

        for (std::size_t pollIdx = 1; pollIdx < pollFds.size(); ++pollIdx) {
            if ((pollFds[pollIdx].revents & POLLIN) == 0) {
                continue;
            }

            const InputDevice& device = devices[deviceIndices[pollIdx - 1]];
            input_event ev{};
            while (read(device.fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
                if (!stage1Running.load(std::memory_order_acquire)) {
                    break;
                }

                // Passive mouse-click observation (never grabbed, never blocked).
                if (device.isPointer && !device.grabbed) {
                    if (ev.type == EV_KEY && ev.value == 1 &&
                        (ev.code == BTN_LEFT || ev.code == BTN_RIGHT || ev.code == BTN_MIDDLE)) {
                        if (inputCallbacks.onMouseButtonPressed) {
                            inputCallbacks.onMouseButtonPressed();
                        }
                    }
                    continue;
                }

                if (!device.grabbed || ev.type != EV_KEY) {
                    continue;
                }

                const std::uint16_t code = ev.code;
                const std::int32_t value = ev.value; // 0=up, 1=down, 2=repeat
                const bool isDown = (value != 0);

                // Update physical modifier state.
                switch (code) {
                    case KEY_LEFTCTRL:
                        mods.leftCtrl = isDown;
                        break;
                    case KEY_RIGHTCTRL:
                        mods.rightCtrl = isDown;
                        break;
                    case KEY_LEFTSHIFT:
                        mods.leftShift = isDown;
                        break;
                    case KEY_RIGHTSHIFT:
                        mods.rightShift = isDown;
                        break;
                    case KEY_LEFTALT:
                        if (!isDown && altLetterSwallowedInChord) {
                            // Suppress bare Left Alt menu-bar activation after swallowing Alt+A..Z.
                            {
                                std::scoped_lock lock(uinputMutex);
                                emitTapKeyLocked(KEY_F24);
                            }
                            altLetterSwallowedInChord = false;
                        }
                        mods.leftAlt = isDown;
                        break;
                    case KEY_RIGHTALT:
                        mods.rightAlt = isDown;
                        break;
                    case KEY_LEFTMETA:
                        mods.leftMeta = isDown;
                        break;
                    case KEY_RIGHTMETA:
                        mods.rightMeta = isDown;
                        break;
                    default:
                        break;
                }

                // Handle key-up / key-repeat for keys whose key-down was swallowed.
                if (code < swallowedKeys.size() && swallowedKeys[code]) {
                    if (value == 0) {
                        swallowedKeys[code] = false;
                    }
                    continue;
                }

                if (value == 1) {
                    // 1. Global toggle hotkey Ctrl+Shift+H exits Stage 1 cleanly.
                    if (code == KEY_H && mods.ctrl() && mods.shift() && !mods.alt() &&
                        !mods.meta()) {
                        if (code < swallowedKeys.size()) {
                            swallowedKeys[code] = true;
                        }
                        if (inputCallbacks.onToggleHotkey) {
                            inputCallbacks.onToggleHotkey();
                        }
                        continue;
                    }

                    // 2. Reserved Left Alt + A..Z (mode switching & reserved chords).
                    // Strictly checks Left Alt without Right Alt (AltGr), Ctrl, Shift, or Meta so
                    // AltGr characters (@, {, }, \, €) and Alt+Tab / Alt+F4 stay 100% untouched.
                    if (mods.leftAlt && !mods.rightAlt && !mods.ctrl() && !mods.shift() &&
                        !mods.meta()) {
                        if (const auto letter = mapLetterKeyCode(code); letter.has_value()) {
                            if (code < swallowedKeys.size()) {
                                swallowedKeys[code] = true;
                            }
                            altLetterSwallowedInChord = true;
                            if (inputCallbacks.onReservedAltLetter) {
                                inputCallbacks.onReservedAltLetter(*letter);
                            }
                            continue;
                        }
                    }

                    // 3. Stage-1 Control Keys (Esc always; Space/Enter/Shift+Enter/Tab/Backspace/
                    //    Arrows only when controller says shouldSwallowControlKey == true).
                    if (const auto controlKey = mapEvdevToControlKey(code, mods.ctrl(), mods.alt(),
                                                                     mods.meta(), mods.shift());
                        controlKey.has_value()) {
                        const bool swallow = inputCallbacks.shouldSwallowControlKey &&
                                             inputCallbacks.shouldSwallowControlKey(*controlKey);
                        if (swallow) {
                            if (code < swallowedKeys.size()) {
                                swallowedKeys[code] = true;
                            }
                            if (inputCallbacks.onControlKey) {
                                inputCallbacks.onControlKey(*controlKey);
                            }
                            continue;
                        }
                    }

                    // 4. Normal typing key: notify VAD typing-click suppression gate.
                    if (!isModifierKeyCode(code) && inputCallbacks.onTypingActivity) {
                        inputCallbacks.onTypingActivity();
                    }
                }

                // Forward unswallowed keystroke immediately to virtual uinput keyboard.
                emitKeyAndSync(code, value);
            }
        }
    }

    closeDevices(devices);
}

void LinuxInputProxy::closeDevices(std::vector<InputDevice>& devices) {
    for (auto& device : devices) {
        if (device.fd >= 0) {
            if (device.grabbed) {
                (void)ioctl(device.fd, EVIOCGRAB, 0);
                device.grabbed = false;
            }
            close(device.fd);
            device.fd = -1;
        }
    }
    devices.clear();
}

std::vector<LinuxInputProxy::InputDevice> LinuxInputProxy::discoverDevices(bool includePointers) {
    std::vector<InputDevice> results;
    DIR* dir = opendir("/dev/input");
    if (dir == nullptr) {
        return results;
    }

    std::vector<std::string> eventPaths;
    while (const dirent* entry = readdir(dir)) {
        const std::string_view name(entry->d_name);
        if (name.starts_with("event")) {
            eventPaths.push_back(std::string{"/dev/input/"} + std::string{name});
        }
    }
    closedir(dir);
    std::ranges::sort(eventPaths);

    for (const auto& path : eventPaths) {
        const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }

        std::array<char, 256> nameBuf{};
        if (ioctl(fd, EVIOCGNAME(static_cast<int>(nameBuf.size() - 1)), nameBuf.data()) < 0) {
            std::strncpy(nameBuf.data(), "unknown", nameBuf.size() - 1);
        }

        // Never open or grab our own virtual uinput keyboard (would cause an infinite loop).
        if (std::string_view(nameBuf.data()) == virtualKeyboardName) {
            close(fd);
            continue;
        }

        std::array<unsigned char, (EV_MAX / 8) + 1> evBits{};
        std::array<unsigned char, (KEY_MAX / 8) + 1> keyBits{};
        std::array<unsigned char, (REL_MAX / 8) + 1> relBits{};
        if (ioctl(fd, EVIOCGBIT(0, static_cast<int>(evBits.size())), evBits.data()) < 0 ||
            !testBit(evBits, EV_KEY) ||
            ioctl(fd, EVIOCGBIT(EV_KEY, static_cast<int>(keyBits.size())), keyBits.data()) < 0) {
            close(fd);
            continue;
        }

        const bool hasRelativeAxes =
            testBit(evBits, EV_REL) &&
            ioctl(fd, EVIOCGBIT(EV_REL, static_cast<int>(relBits.size())), relBits.data()) >= 0 &&
            (testBit(relBits, REL_X) || testBit(relBits, REL_Y));
        const bool hasTypingKeys = !hasRelativeAxes && testBit(keyBits, KEY_A) &&
                                   testBit(keyBits, KEY_ENTER) && testBit(keyBits, KEY_SPACE);
        const bool hasMouseButtons = testBit(keyBits, BTN_LEFT);

        if (!hasTypingKeys && !(includePointers && hasMouseButtons)) {
            close(fd);
            continue;
        }

        results.push_back(InputDevice{
            .fd = fd,
            .path = path,
            .name = std::string{nameBuf.data()},
            .isKeyboard = hasTypingKeys,
            .isPointer = hasMouseButtons,
            .grabbed = false,
        });
    }

    return results;
}

} // namespace mesharet::platform
