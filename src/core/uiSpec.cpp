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
    if (actionId == uiActionId::promptClick) {
        return UiAction{.kind = UiActionKind::promptClick};
    }
    if (actionId == uiActionId::promptAbort) {
        return UiAction{.kind = UiActionKind::promptAbort};
    }
    if (actionId == uiActionId::promptSave) {
        return UiAction{.kind = UiActionKind::promptSave};
    }
    if (actionId == uiActionId::promptRerecord) {
        return UiAction{.kind = UiActionKind::promptRerecord};
    }
    if (actionId == uiActionId::promptClear) {
        return UiAction{.kind = UiActionKind::promptClear};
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
        case UiTone::attentionMuted:
            return "attentionMuted";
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

namespace {

[[nodiscard]] std::string buildTooltipPreview(std::string_view text, std::size_t maxChars = 180U) {
    if (text.size() <= maxChars) {
        return std::string{text};
    }
    return std::string{text.substr(0, maxChars)} + "...";
}

[[nodiscard]] HudPillSpec buildPromptAmendmentPill(PromptAmendmentState promptState,
                                                   DictationMode activeMode,
                                                   std::string_view promptText) {
    switch (promptState) {
        case PromptAmendmentState::recording:
            return HudPillSpec{
                .id = "promptAmendment",
                .label = "Ctx",
                .tooltip = "Recording context prompt (click to finish, Esc to cancel)",
                .tone = UiTone::urgent,
                .sizeHint = UiSizeHint::standard,
                .actionId = std::string{uiActionId::promptClick},
                .active = true,
                .groupedWithNext = false,
            };
        case PromptAmendmentState::processing:
            return HudPillSpec{
                .id = "promptAmendment",
                .label = "...",
                .tooltip = "Processing context prompt...",
                .tone = UiTone::processing,
                .sizeHint = UiSizeHint::standard,
                .actionId = "",
                .active = false,
                .groupedWithNext = false,
            };
        case PromptAmendmentState::active: {
            const bool dimmedForVerbatim = (activeMode == DictationMode::verbatim);
            const std::string preview = buildTooltipPreview(promptText);
            std::string tooltip =
                dimmedForVerbatim
                    ? "Context prompt saved (inactive in Verbatim mode; click to view/edit)"
                    : "Active context prompt (click to view/edit)";
            if (!preview.empty()) {
                tooltip.append(":\n");
                tooltip.append(preview);
            }
            return HudPillSpec{
                .id = "promptAmendment",
                .label = "Ctx",
                .tooltip = std::move(tooltip),
                .tone = dimmedForVerbatim ? UiTone::attentionMuted : UiTone::attention,
                .sizeHint = UiSizeHint::standard,
                .actionId = std::string{uiActionId::promptClick},
                .active = !dimmedForVerbatim,
                .groupedWithNext = false,
            };
        }
        case PromptAmendmentState::empty:
            break;
    }
    return HudPillSpec{
        .id = "promptAmendment",
        .label = "Ctx",
        .tooltip = "Record custom context prompt",
        .tone = UiTone::neutral,
        .sizeHint = UiSizeHint::standard,
        .actionId = std::string{uiActionId::promptClick},
        .active = false,
        .groupedWithNext = false,
    };
}

} // namespace

HudSnapshot buildHudSnapshot(HudVisualState state, DictationMode activeMode,
                             std::string_view statusText, bool visible,
                             PromptAmendmentState promptState, std::string_view promptText) {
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

    // 3. Persistent Prompt Amendment (context prompt) pill.
    snapshot.pills.push_back(buildPromptAmendmentPill(promptState, activeMode, promptText));

    // 4. About pill.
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

    // 5. Stop pill.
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

TextEditDialogSpec buildPromptAmendmentDialogSpec(std::string_view currentAmendment) {
    return TextEditDialogSpec{
        .id = "promptAmendment",
        .title = "Prompt Amendment (Context Prompt)",
        .description =
            "Embedded into Copy Edit (C), Editorial (E), and Command Line (T) prompts. "
            "Ignored in Verbatim (V) mode.",
        .text = std::string{currentAmendment},
        .placeholder = "Enter or edit your session context prompt...",
        .buttons =
            {
                DialogButtonSpec{
                    .label = "Save",
                    .actionId = std::string{uiActionId::promptSave},
                    .tone = UiTone::active,
                    .submitsText = true,
                    .isDefault = true,
                    .isCancel = false,
                },
                DialogButtonSpec{
                    .label = "Re-record",
                    .actionId = std::string{uiActionId::promptRerecord},
                    .tone = UiTone::attention,
                    .submitsText = false,
                    .isDefault = false,
                    .isCancel = false,
                },
                DialogButtonSpec{
                    .label = "Delete",
                    .actionId = std::string{uiActionId::promptClear},
                    .tone = UiTone::urgent,
                    .submitsText = false,
                    .isDefault = false,
                    .isCancel = false,
                },
                DialogButtonSpec{
                    .label = "Close",
                    .actionId = "",
                    .tone = UiTone::neutral,
                    .submitsText = false,
                    .isDefault = false,
                    .isCancel = true,
                },
            },
    };
}

DesktopUiSnapshot buildDesktopUiSnapshot(Stage stage, HudVisualState hudState,
                                         DictationMode activeMode, std::string_view statusText,
                                         bool hasSpeech, bool processing, bool hudVisible,
                                         bool autostartEnabled, PromptAmendmentState promptState,
                                         std::string_view promptText) {
    return DesktopUiSnapshot{
        .stage = stage,
        .hasSpeech = hasSpeech,
        .processing = processing,
        .hud = buildHudSnapshot(hudState, activeMode, statusText, hudVisible, promptState,
                                promptText),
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

std::string serializeTextEditDialogJson(const TextEditDialogSpec& dialog) {
    nlohmann::json buttonsJson = nlohmann::json::array();
    for (const auto& button : dialog.buttons) {
        buttonsJson.push_back({
            {"label", button.label},
            {"actionId", button.actionId},
            {"tone", uiToneName(button.tone)},
            {"submitsText", button.submitsText},
            {"isDefault", button.isDefault},
            {"isCancel", button.isCancel},
        });
    }
    const nlohmann::json root = {
        {"id", dialog.id},
        {"title", dialog.title},
        {"description", dialog.description},
        {"text", dialog.text},
        {"placeholder", dialog.placeholder},
        {"buttons", std::move(buttonsJson)},
    };
    return root.dump();
}

} // namespace mesharet::core
