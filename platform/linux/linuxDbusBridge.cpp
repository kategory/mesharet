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

#include "platform/linux/linuxDbusBridge.hpp"

#include <systemd/sd-bus.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

namespace mesharet::platform {

namespace {

constexpr const char* dbusServiceName = "de.kategory.Mesharet";
constexpr const char* dbusObjectPath = "/de/kategory/Mesharet";
constexpr const char* dbusInterfaceName = "de.kategory.Mesharet";

constexpr const char* shellBridgeObjectPath = "/de/kategory/Mesharet/ShellBridge";
constexpr const char* shellBridgeInterfaceName = "de.kategory.Mesharet.ShellBridge";
constexpr std::uint64_t bridgeCallTimeoutUsec = 600000ULL;

[[nodiscard]] std::string formatSdBusError(std::string_view context, int errorCode,
                                           const sd_bus_error* busError = nullptr) {
    if (busError != nullptr && sd_bus_error_is_set(busError) != 0 && busError->message != nullptr) {
        return std::string{context} + ": " + std::string{busError->message};
    }
    return std::string{context} + ": " + std::strerror(-errorCode);
}

} // namespace

LinuxDbusBridge::~LinuxDbusBridge() {
    shutdown();
}

std::expected<bool, std::string> LinuxDbusBridge::initialize(LinuxDbusCallbacks callbacks) {
    shutdown();
    dbusCallbacks = std::move(callbacks);

    int result = sd_bus_open_user(&bus);
    if (result < 0 || bus == nullptr) {
        return std::unexpected(formatSdBusError("Failed to connect to user Session D-Bus", result));
    }

    static const std::array<sd_bus_vtable, 19> vtable = {{
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("ToggleListening", "", "", &LinuxDbusBridge::methodToggleListening,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("StopListening", "", "", &LinuxDbusBridge::methodStopListening,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("CycleMode", "", "", &LinuxDbusBridge::methodCycleMode,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("SetMode", "s", "", &LinuxDbusBridge::methodSetMode,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Quit", "", "", &LinuxDbusBridge::methodQuit, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("GetState", "", "sssssbbb", &LinuxDbusBridge::methodGetState,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("GetConfig", "", "ssb", &LinuxDbusBridge::methodGetConfig,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("SetMistralApiKey", "s", "bs", &LinuxDbusBridge::methodSetMistralApiKey,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("DeferApiKeyPrompt", "", "bs", &LinuxDbusBridge::methodDeferApiKeyPrompt,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("GetAutostart", "", "b", &LinuxDbusBridge::methodGetAutostart,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("SetAutostart", "b", "bs", &LinuxDbusBridge::methodSetAutostart,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("RegisterShellBridge", "s", "", &LinuxDbusBridge::methodRegisterShellBridge,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("NotifyFocusChanged", "us", "", &LinuxDbusBridge::methodNotifyFocusChanged,
                      SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("NotifyHudPointerState", "b", "",
                      &LinuxDbusBridge::methodNotifyHudPointerState, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_SIGNAL("StateChanged", "sssssbbb", 0),
        SD_BUS_SIGNAL("NotificationRequested", "ssb", 0),
        SD_BUS_SIGNAL("ConfigPromptRequested", "s", 0),
        SD_BUS_VTABLE_END,
    }};

    result = sd_bus_add_object_vtable(bus, &objectSlot, dbusObjectPath, dbusInterfaceName,
                                      vtable.data(), this);
    if (result < 0) {
        shutdown();
        return std::unexpected(formatSdBusError("Failed to register D-Bus object vtable", result));
    }

    result = sd_bus_match_signal(
        bus, &nameOwnerMatchSlot, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "NameOwnerChanged", &LinuxDbusBridge::signalNameOwnerChanged, this);
    if (result < 0) {
        shutdown();
        return std::unexpected(
            formatSdBusError("Failed to subscribe to D-Bus NameOwnerChanged", result));
    }

    result = sd_bus_request_name(bus, dbusServiceName, 0);
    if (result == -EEXIST || result == -EALREADY) {
        shutdown();
        return true; // Another instance already owns de.kategory.Mesharet.
    }
    if (result < 0) {
        shutdown();
        return std::unexpected(
            formatSdBusError("Failed to claim D-Bus name de.kategory.Mesharet", result));
    }

    return false;
}

void LinuxDbusBridge::shutdown() {
    shellBridgeBusName.clear();
    if (nameOwnerMatchSlot != nullptr) {
        sd_bus_slot_unref(nameOwnerMatchSlot);
        nameOwnerMatchSlot = nullptr;
    }
    if (objectSlot != nullptr) {
        sd_bus_slot_unref(objectSlot);
        objectSlot = nullptr;
    }
    if (bus != nullptr) {
        sd_bus_flush_close_unref(bus);
        bus = nullptr;
    }
}

int LinuxDbusBridge::busFd() const noexcept {
    if (bus == nullptr) {
        return -1;
    }
    return sd_bus_get_fd(bus);
}

int LinuxDbusBridge::busEvents() const noexcept {
    if (bus == nullptr) {
        return 0;
    }
    const int events = sd_bus_get_events(bus);
    return (events > 0) ? events : 0;
}

int LinuxDbusBridge::busTimeoutMs(int maxTimeoutMs) const noexcept {
    if (bus == nullptr) {
        return maxTimeoutMs;
    }
    std::uint64_t timeoutUsec = 0;
    const int result = sd_bus_get_timeout(bus, &timeoutUsec);
    if (result < 0 || timeoutUsec == UINT64_MAX) {
        return maxTimeoutMs;
    }
    const std::uint64_t ms = timeoutUsec / 1000ULL;
    if (ms >= static_cast<std::uint64_t>(maxTimeoutMs)) {
        return maxTimeoutMs;
    }
    return static_cast<int>(ms);
}

void LinuxDbusBridge::processPending() {
    if (bus == nullptr) {
        return;
    }
    while (sd_bus_process(bus, nullptr) > 0) {
    }
    (void)sd_bus_flush(bus);
}

void LinuxDbusBridge::emitStateChanged(const LinuxHudSnapshot& snapshot) {
    if (bus == nullptr) {
        return;
    }
    (void)sd_bus_emit_signal(bus, dbusObjectPath, dbusInterfaceName, "StateChanged", "sssssbbb",
                             snapshot.stage.c_str(), snapshot.hudState.c_str(),
                             snapshot.modeId.c_str(), snapshot.modeBadge.c_str(),
                             snapshot.statusText.c_str(), snapshot.hasSpeech ? 1 : 0,
                             snapshot.processing ? 1 : 0, snapshot.hudVisible ? 1 : 0);
    (void)sd_bus_flush(bus);
}

void LinuxDbusBridge::emitNotification(std::string_view title, std::string_view body,
                                       bool isError) {
    if (bus == nullptr) {
        return;
    }
    const std::string titleStr{title};
    const std::string bodyStr{body};
    (void)sd_bus_emit_signal(bus, dbusObjectPath, dbusInterfaceName, "NotificationRequested", "ssb",
                             titleStr.c_str(), bodyStr.c_str(), isError ? 1 : 0);
    (void)sd_bus_flush(bus);
}

void LinuxDbusBridge::emitConfigPromptRequested(std::string_view reason) {
    if (bus == nullptr) {
        return;
    }
    const std::string reasonStr{reason};
    (void)sd_bus_emit_signal(bus, dbusObjectPath, dbusInterfaceName, "ConfigPromptRequested", "s",
                             reasonStr.c_str());
    (void)sd_bus_flush(bus);
}

bool LinuxDbusBridge::hasShellBridge() const noexcept {
    return !shellBridgeBusName.empty();
}

std::expected<std::optional<std::string>, std::string> LinuxDbusBridge::getClipboardText() {
    if (bus == nullptr || shellBridgeBusName.empty()) {
        return std::unexpected(
            std::string{"GNOME Shell bridge (mesharet@kategory.de) is not connected."});
    }

    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    sd_bus_message* call = nullptr;

    int result = sd_bus_message_new_method_call(bus, &call, shellBridgeBusName.c_str(),
                                                shellBridgeObjectPath, shellBridgeInterfaceName,
                                                "GetClipboardText");
    if (result < 0) {
        return std::unexpected(formatSdBusError("Failed to create GetClipboardText call", result));
    }

    result = sd_bus_call(bus, call, bridgeCallTimeoutUsec, &error, &reply);
    sd_bus_message_unref(call);
    if (result < 0) {
        const std::string message =
            formatSdBusError("ShellBridge GetClipboardText failed", result, &error);
        sd_bus_error_free(&error);
        return std::unexpected(message);
    }

    int hasText = 0;
    const char* textPtr = nullptr;
    result = sd_bus_message_read(reply, "bs", &hasText, &textPtr);
    sd_bus_error_free(&error);
    if (result < 0) {
        sd_bus_message_unref(reply);
        return std::unexpected(formatSdBusError("Failed to parse GetClipboardText reply", result));
    }

    std::optional<std::string> output;
    if (hasText != 0 && textPtr != nullptr) {
        output = std::string{textPtr};
    }
    sd_bus_message_unref(reply);
    return output;
}

std::expected<void, std::string> LinuxDbusBridge::setClipboardText(std::string_view text) {
    if (bus == nullptr || shellBridgeBusName.empty()) {
        return std::unexpected(
            std::string{"GNOME Shell bridge (mesharet@kategory.de) is not connected."});
    }

    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    sd_bus_message* call = nullptr;

    int result = sd_bus_message_new_method_call(bus, &call, shellBridgeBusName.c_str(),
                                                shellBridgeObjectPath, shellBridgeInterfaceName,
                                                "SetClipboardText");
    if (result < 0) {
        return std::unexpected(formatSdBusError("Failed to create SetClipboardText call", result));
    }

    const std::string textStr{text};
    result = sd_bus_message_append(call, "s", textStr.c_str());
    if (result < 0) {
        sd_bus_message_unref(call);
        return std::unexpected(formatSdBusError("Failed to append clipboard text", result));
    }

    result = sd_bus_call(bus, call, bridgeCallTimeoutUsec, &error, &reply);
    sd_bus_message_unref(call);
    if (result < 0) {
        const std::string message =
            formatSdBusError("ShellBridge SetClipboardText failed", result, &error);
        sd_bus_error_free(&error);
        return std::unexpected(message);
    }

    int ok = 0;
    result = sd_bus_message_read(reply, "b", &ok);
    sd_bus_error_free(&error);
    sd_bus_message_unref(reply);
    if (result < 0 || ok == 0) {
        return std::unexpected(std::string{"GNOME Shell bridge failed to set Wayland clipboard."});
    }

    return {};
}

std::expected<FocusedWindowInfo, std::string> LinuxDbusBridge::getFocusedWindow() {
    if (bus == nullptr || shellBridgeBusName.empty()) {
        return FocusedWindowInfo{};
    }

    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    sd_bus_message* call = nullptr;

    int result = sd_bus_message_new_method_call(bus, &call, shellBridgeBusName.c_str(),
                                                shellBridgeObjectPath, shellBridgeInterfaceName,
                                                "GetFocusedWindow");
    if (result < 0) {
        return std::unexpected(formatSdBusError("Failed to create GetFocusedWindow call", result));
    }

    result = sd_bus_call(bus, call, bridgeCallTimeoutUsec, &error, &reply);
    sd_bus_message_unref(call);
    if (result < 0) {
        const std::string message =
            formatSdBusError("ShellBridge GetFocusedWindow failed", result, &error);
        sd_bus_error_free(&error);
        return std::unexpected(message);
    }

    std::uint32_t windowId = 0;
    const char* wmClassPtr = nullptr;
    int pointerOverHud = 0;
    result = sd_bus_message_read(reply, "usb", &windowId, &wmClassPtr, &pointerOverHud);
    sd_bus_error_free(&error);
    if (result < 0) {
        sd_bus_message_unref(reply);
        return std::unexpected(formatSdBusError("Failed to parse GetFocusedWindow reply", result));
    }

    FocusedWindowInfo info{
        .windowId = windowId,
        .wmClass = (wmClassPtr != nullptr) ? std::string{wmClassPtr} : std::string{},
        .pointerOverHud = (pointerOverHud != 0),
    };
    sd_bus_message_unref(reply);
    return info;
}

void LinuxDbusBridge::handleNameOwnerChanged(std::string_view name, std::string_view newOwner) {
    if (!shellBridgeBusName.empty() && name == shellBridgeBusName && newOwner.empty()) {
        shellBridgeBusName.clear();
        if (dbusCallbacks.onShellBridgeAvailabilityChanged) {
            dbusCallbacks.onShellBridgeAvailabilityChanged(false);
        }
    }
}

int LinuxDbusBridge::methodToggleListening(sd_bus_message* msg, void* userdata,
                                           sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && self->dbusCallbacks.onToggleListening) {
        self->dbusCallbacks.onToggleListening();
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::methodStopListening(sd_bus_message* msg, void* userdata,
                                         sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && self->dbusCallbacks.onStopListening) {
        self->dbusCallbacks.onStopListening();
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::methodCycleMode(sd_bus_message* msg, void* userdata,
                                     sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && self->dbusCallbacks.onCycleMode) {
        self->dbusCallbacks.onCycleMode();
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::methodSetMode(sd_bus_message* msg, void* userdata,
                                   sd_bus_error* /*retError*/) {
    const char* modeId = nullptr;
    const int readResult = sd_bus_message_read(msg, "s", &modeId);
    if (readResult < 0) {
        return readResult;
    }
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && modeId != nullptr && self->dbusCallbacks.onSetMode) {
        self->dbusCallbacks.onSetMode(modeId);
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::methodQuit(sd_bus_message* msg, void* userdata, sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && self->dbusCallbacks.onQuit) {
        self->dbusCallbacks.onQuit();
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::methodGetState(sd_bus_message* msg, void* userdata,
                                    sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    LinuxHudSnapshot snapshot;
    if (self != nullptr && self->dbusCallbacks.onGetState) {
        snapshot = self->dbusCallbacks.onGetState();
    }
    return sd_bus_reply_method_return(
        msg, "sssssbbb", snapshot.stage.c_str(), snapshot.hudState.c_str(), snapshot.modeId.c_str(),
        snapshot.modeBadge.c_str(), snapshot.statusText.c_str(), snapshot.hasSpeech ? 1 : 0,
        snapshot.processing ? 1 : 0, snapshot.hudVisible ? 1 : 0);
}

int LinuxDbusBridge::methodGetConfig(sd_bus_message* msg, void* userdata,
                                     sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    LinuxConfigSnapshot snapshot;
    if (self != nullptr && self->dbusCallbacks.onGetConfig) {
        snapshot = self->dbusCallbacks.onGetConfig();
    }
    return sd_bus_reply_method_return(msg, "ssb", snapshot.mistralApiKey.c_str(),
                                      snapshot.configPath.c_str(),
                                      snapshot.envOverrideActive ? 1 : 0);
}

int LinuxDbusBridge::methodSetMistralApiKey(sd_bus_message* msg, void* userdata,
                                            sd_bus_error* /*retError*/) {
    const char* apiKey = nullptr;
    const int readResult = sd_bus_message_read(msg, "s", &apiKey);
    if (readResult < 0) {
        return readResult;
    }

    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self == nullptr || !self->dbusCallbacks.onSetMistralApiKey) {
        return sd_bus_reply_method_return(msg, "bs", 0, "Configuration handler unavailable.");
    }

    const auto saveResult =
        self->dbusCallbacks.onSetMistralApiKey((apiKey != nullptr) ? std::string_view{apiKey}
                                                                   : std::string_view{});
    if (!saveResult) {
        return sd_bus_reply_method_return(msg, "bs", 0, saveResult.error().c_str());
    }
    return sd_bus_reply_method_return(msg, "bs", 1, "");
}

int LinuxDbusBridge::methodDeferApiKeyPrompt(sd_bus_message* msg, void* userdata,
                                             sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self == nullptr || !self->dbusCallbacks.onDeferApiKeyPrompt) {
        return sd_bus_reply_method_return(msg, "bs", 0, "Configuration handler unavailable.");
    }
    const auto result = self->dbusCallbacks.onDeferApiKeyPrompt();
    if (!result) {
        return sd_bus_reply_method_return(msg, "bs", 0, result.error().c_str());
    }
    return sd_bus_reply_method_return(msg, "bs", 1, "");
}

int LinuxDbusBridge::methodGetAutostart(sd_bus_message* msg, void* userdata,
                                        sd_bus_error* /*retError*/) {
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    bool enabled = false;
    if (self != nullptr && self->dbusCallbacks.onGetAutostart) {
        enabled = self->dbusCallbacks.onGetAutostart();
    }
    return sd_bus_reply_method_return(msg, "b", enabled ? 1 : 0);
}

int LinuxDbusBridge::methodSetAutostart(sd_bus_message* msg, void* userdata,
                                        sd_bus_error* /*retError*/) {
    int enabled = 0;
    const int readResult = sd_bus_message_read(msg, "b", &enabled);
    if (readResult < 0) {
        return readResult;
    }

    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self == nullptr || !self->dbusCallbacks.onSetAutostart) {
        return sd_bus_reply_method_return(msg, "bs", 0, "Autostart handler unavailable.");
    }

    const auto result = self->dbusCallbacks.onSetAutostart(enabled != 0);
    if (!result) {
        return sd_bus_reply_method_return(msg, "bs", 0, result.error().c_str());
    }
    return sd_bus_reply_method_return(msg, "bs", 1, "");
}

int LinuxDbusBridge::methodRegisterShellBridge(sd_bus_message* msg, void* userdata,
                                               sd_bus_error* /*retError*/) {
    const char* requestedName = nullptr;
    const int readResult = sd_bus_message_read(msg, "s", &requestedName);
    if (readResult < 0) {
        return readResult;
    }

    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr) {
        const char* sender = sd_bus_message_get_sender(msg);
        const std::string resolvedName =
            (requestedName != nullptr && requestedName[0] != '\0')
                ? std::string{requestedName}
                : ((sender != nullptr) ? std::string{sender} : std::string{});
        const bool wasConnected = !self->shellBridgeBusName.empty();
        self->shellBridgeBusName = resolvedName;
        if (!wasConnected && !self->shellBridgeBusName.empty() &&
            self->dbusCallbacks.onShellBridgeAvailabilityChanged) {
            self->dbusCallbacks.onShellBridgeAvailabilityChanged(true);
        }
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::methodNotifyFocusChanged(sd_bus_message* msg, void* userdata,
                                              sd_bus_error* /*retError*/) {
    std::uint32_t windowId = 0;
    const char* wmClass = nullptr;
    const int readResult = sd_bus_message_read(msg, "us", &windowId, &wmClass);
    if (readResult < 0) {
        return readResult;
    }
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && self->dbusCallbacks.onFocusChanged) {
        self->dbusCallbacks.onFocusChanged(
            windowId, (wmClass != nullptr) ? std::string_view{wmClass} : std::string_view{});
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::methodNotifyHudPointerState(sd_bus_message* msg, void* userdata,
                                                 sd_bus_error* /*retError*/) {
    int pointerOverHud = 0;
    const int readResult = sd_bus_message_read(msg, "b", &pointerOverHud);
    if (readResult < 0) {
        return readResult;
    }
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && self->dbusCallbacks.onHudPointerStateChanged) {
        self->dbusCallbacks.onHudPointerStateChanged(pointerOverHud != 0);
    }
    return sd_bus_reply_method_return(msg, "");
}

int LinuxDbusBridge::signalNameOwnerChanged(sd_bus_message* msg, void* userdata,
                                            sd_bus_error* /*retError*/) {
    const char* name = nullptr;
    const char* oldOwner = nullptr;
    const char* newOwner = nullptr;
    if (sd_bus_message_read(msg, "sss", &name, &oldOwner, &newOwner) < 0) {
        return 0;
    }
    auto* self = static_cast<LinuxDbusBridge*>(userdata);
    if (self != nullptr && name != nullptr && newOwner != nullptr) {
        self->handleNameOwnerChanged(name, newOwner);
    }
    return 0;
}

} // namespace mesharet::platform
