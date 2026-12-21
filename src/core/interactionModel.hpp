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

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace mesharet::core {

enum class Stage : std::uint8_t {
    idle,
    listening,
};

enum class DictationMode : std::uint8_t {
    verbatim,
    copyEdit,
    editorial,
    commandLine,
};

enum class ControlKey : std::uint8_t {
    space,
    enter,
    shiftEnter,
    tab,
    backspace,
    arrowUp,
    arrowDown,
    arrowLeft,
    arrowRight,
    escape,
};

enum class FollowUpKey : std::uint8_t {
    none,
    enter,
    shiftEnter,
    tab,
    arrowUp,
    arrowDown,
    arrowLeft,
    arrowRight,
};

struct InteractionConfig {
    DictationMode initialMode{DictationMode::copyEdit};
    bool doubleEnterSafety{false};
};

struct InteractionAction {
    bool consumed{true};
    bool commitBufferedAudio{false};
    bool appendTrailingSpace{false};
    bool discardBufferedAudio{false};
    bool rescuePendingToClipboard{false};
    bool sendFollowUpImmediately{false};
    FollowUpKey followUpKey{FollowUpKey::none};
    bool cancelPendingPipeline{false};
    Stage nextStage{Stage::idle};
    bool hasSpeechAfter{false};
    bool hudVisible{false};
    bool hudTemporaryAlert{false};
    std::string statusMessage{};
};

[[nodiscard]] constexpr std::array<DictationMode, 4> allBuiltInDictationModes() noexcept {
    return {
        DictationMode::verbatim,
        DictationMode::copyEdit,
        DictationMode::editorial,
        DictationMode::commandLine,
    };
}

[[nodiscard]] std::string_view dictationModeId(DictationMode mode) noexcept;
[[nodiscard]] std::string_view dictationModeKey(DictationMode mode) noexcept;
[[nodiscard]] std::string_view dictationModeLabel(DictationMode mode) noexcept;
[[nodiscard]] std::string_view dictationModeShortLabel(DictationMode mode) noexcept;
[[nodiscard]] std::string_view dictationModeMenuLabel(DictationMode mode) noexcept;
[[nodiscard]] std::string_view dictationModeTooltip(DictationMode mode) noexcept;
[[nodiscard]] std::optional<DictationMode> parseDictationModeId(std::string_view id) noexcept;
[[nodiscard]] bool modePassesEnterThroughByDefault(DictationMode mode) noexcept;

class InteractionController {
public:
    explicit InteractionController(InteractionConfig config = {});

    [[nodiscard]] Stage currentStage() const noexcept;
    [[nodiscard]] DictationMode currentMode() const noexcept;
    [[nodiscard]] bool hasSpeech() const noexcept;
    [[nodiscard]] bool doubleEnterSafetyEnabled() const noexcept;
    [[nodiscard]] const InteractionConfig& config() const noexcept;

    // Fast pure predicate safe to query from platform keyboard hooks before deciding to swallow.
    [[nodiscard]] bool shouldSwallowControlKey(ControlKey key) const noexcept;

    [[nodiscard]] InteractionAction toggleListening();
    [[nodiscard]] InteractionAction enterListening();
    [[nodiscard]] InteractionAction exitListening();
    [[nodiscard]] InteractionAction setHasSpeech(bool speechAvailable);
    [[nodiscard]] InteractionAction setMode(DictationMode mode);
    [[nodiscard]] InteractionAction cycleMode();
    [[nodiscard]] InteractionAction handleControlKey(ControlKey key);
    [[nodiscard]] InteractionAction handleSameWindowClick(bool pipelineBusy);
    [[nodiscard]] InteractionAction handleWindowSwitch(bool pipelineBusy);

private:
    InteractionConfig interactionConfig;
    Stage stage{Stage::idle};
    DictationMode mode{DictationMode::copyEdit};
    bool speechPending{false};
    bool awaitingSecondEnter{false};
};

} // namespace mesharet::core
