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

#pragma once

#include "core/interactionModel.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::core {

enum class HudVisualState : std::uint8_t {
    speechReady,
    listeningFree,
    processing,
    clipboardAlert,
};

enum class UiTone : std::uint8_t {
    neutral,
    muted,
    active,
    attention,
    urgent,
    processing,
    positive,
    stop,
};

enum class UiSizeHint : std::uint8_t {
    compact,
    standard,
    wide,
};

enum class TrayMenuItemKind : std::uint8_t {
    action,
    radio,
    toggle,
    separator,
};

namespace uiActionId {

inline constexpr std::string_view toggleListening = "app.toggleListening";
inline constexpr std::string_view stopListening = "hud.stop";
inline constexpr std::string_view cycleMode = "mode.cycle";
inline constexpr std::string_view selectModePrefix = "mode.select:";
inline constexpr std::string_view toggleAutostart = "app.toggleAutostart";
inline constexpr std::string_view openConfig = "app.openConfig";
inline constexpr std::string_view showAbout = "app.showAbout";
inline constexpr std::string_view quit = "app.quit";

} // namespace uiActionId

enum class UiActionKind : std::uint8_t {
    toggleListening,
    stopListening,
    cycleMode,
    selectMode,
    toggleAutostart,
    openConfig,
    showAbout,
    quit,
};

struct UiAction {
    UiActionKind kind{UiActionKind::toggleListening};
    std::optional<DictationMode> mode;
};

struct HudPillSpec {
    std::string id;
    std::string label;
    std::string tooltip;
    UiTone tone{UiTone::neutral};
    UiSizeHint sizeHint{UiSizeHint::standard};
    std::string actionId;
    bool active{false};
    bool groupedWithNext{false};

    [[nodiscard]] bool isClickable() const noexcept {
        return !actionId.empty();
    }
};

struct HudSnapshot {
    HudVisualState visualState{HudVisualState::listeningFree};
    UiTone dotTone{UiTone::positive};
    UiTone borderTone{UiTone::muted};
    std::string title;
    std::string statusText;
    bool visible{false};
    std::vector<HudPillSpec> pills;
};

struct TrayMenuItemSpec {
    TrayMenuItemKind kind{TrayMenuItemKind::action};
    std::string id;
    std::string label;
    std::string actionId;
    bool checked{false};
    bool enabled{true};
};

struct TrayMenuSpec {
    std::vector<TrayMenuItemSpec> items;
};

struct AboutInfoSpec {
    std::string displayName;
    std::string version;
    std::string gitCommit;
    std::string copyright;
    std::string vendorName;
    std::string spdxIdentifier;
    std::string licenseUrl;
    std::string body;
};

struct DesktopUiSnapshot {
    Stage stage{Stage::idle};
    bool hasSpeech{false};
    bool processing{false};
    HudSnapshot hud;
    TrayMenuSpec trayMenu;
};

[[nodiscard]] std::string makeSelectModeActionId(DictationMode mode);
[[nodiscard]] std::optional<UiAction> parseUiAction(std::string_view actionId) noexcept;

[[nodiscard]] std::string_view hudVisualStateName(HudVisualState state) noexcept;
[[nodiscard]] std::string_view uiToneName(UiTone tone) noexcept;
[[nodiscard]] std::string_view uiSizeHintName(UiSizeHint sizeHint) noexcept;
[[nodiscard]] std::string_view trayMenuItemKindName(TrayMenuItemKind kind) noexcept;

[[nodiscard]] HudSnapshot buildHudSnapshot(HudVisualState state, DictationMode activeMode,
                                           std::string_view statusText, bool visible = true);
[[nodiscard]] TrayMenuSpec buildTrayMenuSpec(Stage stage, DictationMode activeMode,
                                             bool autostartEnabled);
[[nodiscard]] AboutInfoSpec buildAboutInfoSpec();
[[nodiscard]] DesktopUiSnapshot buildDesktopUiSnapshot(Stage stage, HudVisualState hudState,
                                                       DictationMode activeMode,
                                                       std::string_view statusText, bool hasSpeech,
                                                       bool processing, bool hudVisible,
                                                       bool autostartEnabled);

[[nodiscard]] std::string serializeDesktopUiSnapshotJson(const DesktopUiSnapshot& snapshot);
[[nodiscard]] std::string serializeAboutInfoJson(const AboutInfoSpec& aboutInfo);

} // namespace mesharet::core
