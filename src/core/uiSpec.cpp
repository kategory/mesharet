// Copyright (C) 2026 Jörg Kunze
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

#include "core/uiSpec.hpp"

#include "core/licenseInfo.hpp"
#include "core/versionInfo.hpp"

#include <nlohmann/json.hpp>

#include <format>
#include <string>

namespace mesharet::core {

std::string makeSelectModeActionId(DictationMode mode) {
    return std::string{uiActionId::selectModePrefix} + std::string{dictationModeId(mode)};
}

std::optional<UiAction> parseUiAction(std::string_view actionId) noexcept {
    if (actionId == uiActionId::toggleListening) {
        return UiAction{.kind = UiActionKind::toggleListening};
    }
    if (actionId == uiActionId::stopListening) {
        return UiAction{.kind = UiActionKind::stopListening};
    }
    if (actionId == uiActionId::cycleMode) {
        return UiAction{.kind = UiActionKind::cycleMode};
    }
    if (actionId.starts_with(uiActionId::selectModePrefix)) {
        const std::string_view modePart = actionId.substr(uiActionId::selectModePrefix.size());
        if (const auto parsed = parseDictationModeId(modePart); parsed.has_value()) {
            return UiAction{.kind = UiActionKind::selectMode, .mode = *parsed};
        }
        return std::nullopt;
    }
    if (actionId == uiActionId::toggleAutostart) {
        return UiAction{.kind = UiActionKind::toggleAutostart};
    }
    if (actionId == uiActionId::openConfig) {
        return UiAction{.kind = UiActionKind::openConfig};
    }
    if (actionId == uiActionId::showAbout) {
        return UiAction{.kind = UiActionKind::showAbout};
    }
    if (actionId == uiActionId::quit) {
        return UiAction{.kind = UiActionKind::quit};
    }
    return std::nullopt;
}

std::string_view hudVisualStateName(HudVisualState state) noexcept {
    switch (state) {
        case HudVisualState::speechReady:
            return "speechReady";
        case HudVisualState::listeningFree:
            return "listeningFree";
        case HudVisualState::processing:
            return "processing";
        case HudVisualState::clipboardAlert:
            return "clipboardAlert";
    }
    return "listeningFree";
}

std::string_view uiToneName(UiTone tone) noexcept {
    switch (tone) {
        case UiTone::neutral:
            return "neutral";
        case UiTone::muted:
            return "muted";
        case UiTone::active:
            return "active";
        case UiTone::attention:
            return "attention";
        case UiTone::urgent:
            return "urgent";
        case UiTone::processing:
            return "processing";
        case UiTone::positive:
            return "positive";
        case UiTone::stop:
            return "stop";
    }
    return "neutral";
}

std::string_view uiSizeHintName(UiSizeHint sizeHint) noexcept {
    switch (sizeHint) {
        case UiSizeHint::compact:
            return "compact";
        case UiSizeHint::standard:
            return "standard";
        case UiSizeHint::wide:
            return "wide";
    }
    return "standard";
}

std::string_view trayMenuItemKindName(TrayMenuItemKind kind) noexcept {
    switch (kind) {
        case TrayMenuItemKind::action:
            return "action";
        case TrayMenuItemKind::radio:
            return "radio";
        case TrayMenuItemKind::toggle:
            return "toggle";
        case TrayMenuItemKind::separator:
            return "separator";
    }
    return "action";
}

HudSnapshot buildHudSnapshot(HudVisualState state, DictationMode activeMode,
                             std::string_view statusText, bool visible) {
    HudSnapshot snapshot{};
    snapshot.visualState = state;
    snapshot.statusText = std::string{statusText};
    snapshot.visible = visible;

    switch (state) {
        case HudVisualState::speechReady:
            snapshot.dotTone = UiTone::urgent;
            snapshot.borderTone = UiTone::muted;
            snapshot.title = "mesharet \xC2\xB7 SPEECH READY";
            break;
        case HudVisualState::processing:
            snapshot.dotTone = UiTone::processing;
            snapshot.borderTone = UiTone::processing;
            snapshot.title = "mesharet \xC2\xB7 PROCESSING";
            break;
        case HudVisualState::clipboardAlert:
            snapshot.dotTone = UiTone::attention;
            snapshot.borderTone = UiTone::attention;
            snapshot.title = "mesharet \xC2\xB7 COPIED";
            return snapshot;
        case HudVisualState::listeningFree:
            snapshot.dotTone = UiTone::positive;
            snapshot.borderTone = UiTone::muted;
            snapshot.title = "mesharet \xC2\xB7 LISTENING";
            break;
    }

    // 1. Live speech/processing indicator pill (non-clickable).
    HudPillSpec speechPill{
        .id = "speechIndicator",
        .label = "Mic",
        .tooltip = "",
        .tone = UiTone::muted,
        .sizeHint = UiSizeHint::wide,
        .actionId = "",
        .active = false,
        .groupedWithNext = false,
    };
    if (state == HudVisualState::speechReady) {
        speechPill.label = "Speech";
        speechPill.tone = UiTone::attention;
    } else if (state == HudVisualState::processing) {
        speechPill.label = "AI...";
        speechPill.tone = UiTone::processing;
    }
    snapshot.pills.push_back(std::move(speechPill));

    // 2. Mode selection pills derived from the single built-in modes list.
    const auto modes = allBuiltInDictationModes();
    for (std::size_t index = 0; index < modes.size(); ++index) {
        const DictationMode mode = modes[index];
        const bool isActive = (mode == activeMode);
        snapshot.pills.push_back(HudPillSpec{
            .id = std::string{"mode."} + std::string{dictationModeId(mode)},
            .label = std::string{dictationModeKey(mode)},
            .tooltip = std::string{dictationModeTooltip(mode)},
            .tone = isActive ? UiTone::active : UiTone::neutral,
            .sizeHint = UiSizeHint::compact,
            .actionId = makeSelectModeActionId(mode),
            .active = isActive,
            .groupedWithNext = (index + 1U < modes.size()),
        });
    }

    // 3. About pill.
    snapshot.pills.push_back(HudPillSpec{
        .id = "about",
        .label = "i",
        .tooltip = "About Mesharet",
        .tone = UiTone::muted,
        .sizeHint = UiSizeHint::compact,
        .actionId = std::string{uiActionId::showAbout},
        .active = false,
        .groupedWithNext = false,
    });

    // 4. Stop pill.
    snapshot.pills.push_back(HudPillSpec{
        .id = "stop",
        .label = "Esc",
        .tooltip = "Stop listening (Esc)",
        .tone = UiTone::stop,
        .sizeHint = UiSizeHint::standard,
        .actionId = std::string{uiActionId::stopListening},
        .active = false,
        .groupedWithNext = false,
    });

    return snapshot;
}

TrayMenuSpec buildTrayMenuSpec(Stage stage, DictationMode activeMode, bool autostartEnabled) {
    TrayMenuSpec menu{};
    const bool isListening = (stage == Stage::listening);

    menu.items.push_back(TrayMenuItemSpec{
        .kind = TrayMenuItemKind::action,
        .id = "toggleListening",
        .label = isListening ? "Stop Listening (Esc / Ctrl+Shift+H)"
                             : "Start Listening (Ctrl+Shift+H)",
        .actionId = std::string{uiActionId::toggleListening},
        .checked = false,
        .enabled = true,
    });
    menu.items.push_back(TrayMenuItemSpec{
        .kind = TrayMenuItemKind::separator,
        .id = "sepAfterToggle",
    });

    for (const DictationMode mode : allBuiltInDictationModes()) {
        menu.items.push_back(TrayMenuItemSpec{
            .kind = TrayMenuItemKind::radio,
            .id = std::string{"mode."} + std::string{dictationModeId(mode)},
            .label = std::string{dictationModeMenuLabel(mode)},
            .actionId = makeSelectModeActionId(mode),
            .checked = (mode == activeMode),
            .enabled = true,
        });
    }

    menu.items.push_back(TrayMenuItemSpec{
        .kind = TrayMenuItemKind::separator,
        .id = "sepAfterModes",
    });
    menu.items.push_back(TrayMenuItemSpec{
        .kind = TrayMenuItemKind::toggle,
        .id = "autostart",
        .label = "Start with system",
        .actionId = std::string{uiActionId::toggleAutostart},
        .checked = autostartEnabled,
        .enabled = true,
    });
    menu.items.push_back(TrayMenuItemSpec{
        .kind = TrayMenuItemKind::action,
        .id = "config",
        .label = "Configuration...",
        .actionId = std::string{uiActionId::openConfig},
        .checked = false,
        .enabled = true,
    });
    menu.items.push_back(TrayMenuItemSpec{
        .kind = TrayMenuItemKind::action,
        .id = "about",
        .label = std::format("About {}...", licenseInfo::applicationDisplayName),
        .actionId = std::string{uiActionId::showAbout},
        .checked = false,
        .enabled = true,
    });
    menu.items.push_back(TrayMenuItemSpec{
        .kind = TrayMenuItemKind::action,
        .id = "quit",
        .label = "Exit mesharet",
        .actionId = std::string{uiActionId::quit},
        .checked = false,
        .enabled = true,
    });

    return menu;
}

AboutInfoSpec buildAboutInfoSpec() {
    return AboutInfoSpec{
        .displayName = std::string{licenseInfo::applicationDisplayName},
        .version = std::string{versionInfo::version},
        .gitCommit = std::string{versionInfo::gitCommit},
        .copyright = std::string{licenseInfo::copyrightLine},
        .vendorName = std::string{licenseInfo::vendorName},
        .spdxIdentifier = std::string{licenseInfo::spdxIdentifier},
        .licenseUrl = std::string{licenseInfo::licenseUrl},
        .body = std::format(
            "Mesharet is Free Software by {0}, provided under the GNU General Public License v3.0 "
            "or later ({1}). You are free to use, study, modify, and redistribute it under the "
            "terms of the GNU GPL.\n\n"
            "This program is distributed in the hope that it will be useful, but WITHOUT ANY "
            "WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A "
            "PARTICULAR PURPOSE.\n\n"
            "Third-party attributions: see {2}.",
            licenseInfo::vendorName, licenseInfo::spdxIdentifier,
            licenseInfo::thirdPartyLicensesFile),
    };
}

DesktopUiSnapshot buildDesktopUiSnapshot(Stage stage, HudVisualState hudState,
                                         DictationMode activeMode, std::string_view statusText,
                                         bool hasSpeech, bool processing, bool hudVisible,
                                         bool autostartEnabled) {
    return DesktopUiSnapshot{
        .stage = stage,
        .hasSpeech = hasSpeech,
        .processing = processing,
        .hud = buildHudSnapshot(hudState, activeMode, statusText, hudVisible),
        .trayMenu = buildTrayMenuSpec(stage, activeMode, autostartEnabled),
    };
}

std::string serializeDesktopUiSnapshotJson(const DesktopUiSnapshot& snapshot) {
    nlohmann::json pillsJson = nlohmann::json::array();
    for (const auto& pill : snapshot.hud.pills) {
        pillsJson.push_back({
            {"id", pill.id},
            {"label", pill.label},
            {"tooltip", pill.tooltip},
            {"tone", uiToneName(pill.tone)},
            {"sizeHint", uiSizeHintName(pill.sizeHint)},
            {"actionId", pill.actionId},
            {"active", pill.active},
            {"groupedWithNext", pill.groupedWithNext},
        });
    }

    nlohmann::json menuItemsJson = nlohmann::json::array();
    for (const auto& item : snapshot.trayMenu.items) {
        menuItemsJson.push_back({
            {"kind", trayMenuItemKindName(item.kind)},
            {"id", item.id},
            {"label", item.label},
            {"actionId", item.actionId},
            {"checked", item.checked},
            {"enabled", item.enabled},
        });
    }

    const nlohmann::json root = {
        {"stage", (snapshot.stage == Stage::listening) ? "listening" : "idle"},
        {"hasSpeech", snapshot.hasSpeech},
        {"processing", snapshot.processing},
        {"hud",
         {
             {"visualState", hudVisualStateName(snapshot.hud.visualState)},
             {"dotTone", uiToneName(snapshot.hud.dotTone)},
             {"borderTone", uiToneName(snapshot.hud.borderTone)},
             {"title", snapshot.hud.title},
             {"statusText", snapshot.hud.statusText},
             {"visible", snapshot.hud.visible},
             {"pills", std::move(pillsJson)},
         }},
        {"trayMenu",
         {
             {"items", std::move(menuItemsJson)},
         }},
    };
    return root.dump();
}

std::string serializeAboutInfoJson(const AboutInfoSpec& aboutInfo) {
    const nlohmann::json root = {
        {"displayName", aboutInfo.displayName},
        {"version", aboutInfo.version},
        {"gitCommit", aboutInfo.gitCommit},
        {"copyright", aboutInfo.copyright},
        {"vendorName", aboutInfo.vendorName},
        {"spdxIdentifier", aboutInfo.spdxIdentifier},
        {"licenseUrl", aboutInfo.licenseUrl},
        {"body", aboutInfo.body},
    };
    return root.dump();
}

} // namespace mesharet::core
