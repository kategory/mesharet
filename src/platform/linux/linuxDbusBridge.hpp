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

#include <systemd/sd-bus.h>

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace mesharet::platform {

struct LinuxHudSnapshot {
    std::string stage{"idle"};
    std::string hudState{"listeningFree"};
    std::string modeId{"copyEdit"};
    std::string modeBadge{"C - Copy Edit"};
    std::string statusText{"Idle"};
    bool hasSpeech{false};
    bool processing{false};
    bool hudVisible{false};
};

struct FocusedWindowInfo {
    std::uint32_t windowId{0};
    std::string wmClass;
    bool pointerOverHud{false};
};

struct LinuxConfigSnapshot {
    std::string mistralApiKey;
    std::string configPath;
    bool envOverrideActive{false};
};

struct LinuxDbusCallbacks {
    std::function<void()> onToggleListening;
    std::function<void()> onStopListening;
    std::function<void()> onCycleMode;
    std::function<void(std::string_view)> onSetMode;
    std::function<void()> onQuit;
    std::function<LinuxHudSnapshot()> onGetState;
    std::function<LinuxConfigSnapshot()> onGetConfig;
    std::function<std::expected<void, std::string>(std::string_view)> onSetMistralApiKey;
    std::function<std::expected<void, std::string>()> onDeferApiKeyPrompt;
    std::function<bool()> onGetAutostart;
    std::function<std::expected<void, std::string>(bool)> onSetAutostart;
    std::function<void(bool)> onShellBridgeAvailabilityChanged;
    std::function<void(std::uint32_t, std::string_view)> onFocusChanged;
    std::function<void(bool)> onHudPointerStateChanged;
};

// Session D-Bus service (de.kategory.Mesharet) backed by libsystemd's sd-bus.
// Decouples the compositor-independent C++ daemon from desktop-specific shell bridges
// (initially GNOME 48 via mesharet@kategory.de).
class LinuxDbusBridge {
public:
    LinuxDbusBridge() = default;
    ~LinuxDbusBridge();

    LinuxDbusBridge(const LinuxDbusBridge&) = delete;
    LinuxDbusBridge& operator=(const LinuxDbusBridge&) = delete;
    LinuxDbusBridge(LinuxDbusBridge&&) = delete;
    LinuxDbusBridge& operator=(LinuxDbusBridge&&) = delete;

    // Connects to the user session bus and claims de.kategory.Mesharet.
    // Returns alreadyRunning = true if another mesharet instance already owns the bus name.
    [[nodiscard]] std::expected<bool, std::string> initialize(LinuxDbusCallbacks callbacks);
    void shutdown();

    [[nodiscard]] int busFd() const noexcept;
    [[nodiscard]] int busEvents() const noexcept;
    [[nodiscard]] int busTimeoutMs(int maxTimeoutMs) const noexcept;
    void processPending();

    void emitStateChanged(const LinuxHudSnapshot& snapshot);
    void emitNotification(std::string_view title, std::string_view body, bool isError);
    void emitConfigPromptRequested(std::string_view reason);

    [[nodiscard]] bool hasShellBridge() const noexcept;
    [[nodiscard]] std::expected<std::optional<std::string>, std::string> getClipboardText();
    [[nodiscard]] std::expected<void, std::string> setClipboardText(std::string_view text);
    [[nodiscard]] std::expected<FocusedWindowInfo, std::string> getFocusedWindow();

private:
    sd_bus* bus{nullptr};
    sd_bus_slot* objectSlot{nullptr};
    sd_bus_slot* nameOwnerMatchSlot{nullptr};
    LinuxDbusCallbacks dbusCallbacks;
    std::string shellBridgeBusName;

    void handleNameOwnerChanged(std::string_view name, std::string_view newOwner);

    static int methodToggleListening(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodStopListening(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodCycleMode(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodSetMode(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodQuit(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodGetState(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodGetConfig(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodSetMistralApiKey(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodDeferApiKeyPrompt(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodGetAutostart(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodSetAutostart(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
    static int methodRegisterShellBridge(sd_bus_message* msg, void* userdata,
                                         sd_bus_error* retError);
    static int methodNotifyFocusChanged(sd_bus_message* msg, void* userdata,
                                        sd_bus_error* retError);
    static int methodNotifyHudPointerState(sd_bus_message* msg, void* userdata,
                                           sd_bus_error* retError);
    static int signalNameOwnerChanged(sd_bus_message* msg, void* userdata, sd_bus_error* retError);
};

} // namespace mesharet::platform
