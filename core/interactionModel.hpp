#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace mesharet::core {

enum class Stage : std::uint8_t {
    idle,
    listening,
};

enum class DictationMode : std::uint8_t {
    rawTranscript,
    lightPolish,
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
    std::string staticTestText{"Hello from mesharet"};
    DictationMode initialMode{DictationMode::rawTranscript};
    bool doubleEnterSafety{false};
    // Prototype convenience (no live microphone yet): arm simulated speech upon entering Stage 1.
    bool startWithSimulatedSpeech{true};
};

struct InteractionAction {
    bool consumed{true};
    std::string textToInsert{};
    FollowUpKey followUpKey{FollowUpKey::none};
    std::string textToCopyToClipboard{};
    bool cancelPendingPipeline{false};
    Stage nextStage{Stage::idle};
    bool hasSpeechAfter{false};
    bool hudVisible{false};
    bool hudTemporaryAlert{false};
    std::string statusMessage{};
};

[[nodiscard]] std::string_view dictationModeLabel(DictationMode mode) noexcept;
[[nodiscard]] std::string_view dictationModeShortLabel(DictationMode mode) noexcept;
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
    [[nodiscard]] InteractionAction simulateSpeech();
    [[nodiscard]] InteractionAction setMode(DictationMode mode);
    [[nodiscard]] InteractionAction cycleMode();
    [[nodiscard]] InteractionAction handleControlKey(ControlKey key);
    [[nodiscard]] InteractionAction handleSameWindowClick(bool pipelineBusy);
    [[nodiscard]] InteractionAction handleWindowSwitch(bool pipelineBusy);

private:
    InteractionConfig interactionConfig;
    Stage stage{Stage::idle};
    DictationMode mode{DictationMode::rawTranscript};
    bool speechPending{false};
    bool awaitingSecondEnter{false};
};

} // namespace mesharet::core
