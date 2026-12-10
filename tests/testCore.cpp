#include "core/greeting.hpp"
#include "core/interactionModel.hpp"
#include "core/versionInfo.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <print>
#include <string_view>

namespace {

[[nodiscard]] bool expect(bool condition, std::string_view message) {
    if (!condition) {
        std::println(stderr, "FAIL: {}", message);
        return false;
    }
    return true;
}

[[nodiscard]] bool testGreetingAndVersion() {
    const auto greeting = mesharet::core::getGreeting();
    if (!expect(greeting.has_value(), "getGreeting() must succeed")) {
        return false;
    }

    constexpr std::string_view expectedGreeting = "Hello World from mesharet (C++23 Core)!";
    if (!expect(*greeting == expectedGreeting, "getGreeting() text mismatch")) {
        return false;
    }

    return expect(!mesharet::core::versionInfo::version.empty(),
                  "versionInfo::version must not be empty");
}

[[nodiscard]] bool testHasSpeechAndControlKeys() {
    using mesharet::core::ControlKey;
    using mesharet::core::DictationMode;
    using mesharet::core::FollowUpKey;
    using mesharet::core::InteractionController;
    using mesharet::core::Stage;

    InteractionController controller;
    if (!expect(controller.currentStage() == Stage::idle && !controller.hasSpeech(),
                "initial stage must be idle without speech")) {
        return false;
    }

    // Control keys in Stage 0 (idle) must never be swallowed or inject text.
    if (!expect(!controller.shouldSwallowControlKey(ControlKey::enter) &&
                    !controller.shouldSwallowControlKey(ControlKey::escape),
                "idle stage must not swallow keys")) {
        return false;
    }

    // Toggle into Stage 1 (listening). Prototype starts with simulated speech ready.
    const auto start = controller.toggleListening();
    if (!expect(start.nextStage == Stage::listening && start.hudVisible && controller.hasSpeech(),
                "toggleListening must enter listening stage with simulated speech")) {
        return false;
    }

    // Enter with hasSpeech == true: insert text + pass Enter through, reset hasSpeech -> false.
    const auto enterAction = controller.handleControlKey(ControlKey::enter);
    if (!expect(enterAction.consumed && enterAction.textToInsert == "Hello from mesharet" &&
                    enterAction.followUpKey == FollowUpKey::enter && !controller.hasSpeech(),
                "Enter with speech must insert text + Enter and reset hasSpeech")) {
        return false;
    }

    // With hasSpeech == false, Space/Enter/Tab/Backspace/Arrows pass straight through 1:1.
    for (const ControlKey key :
         {ControlKey::space, ControlKey::enter, ControlKey::shiftEnter, ControlKey::tab,
          ControlKey::backspace, ControlKey::arrowUp, ControlKey::arrowDown, ControlKey::arrowLeft,
          ControlKey::arrowRight}) {
        if (!expect(!controller.shouldSwallowControlKey(key),
                    "control key must pass through when hasSpeech == false")) {
            return false;
        }
        const auto passthrough = controller.handleControlKey(key);
        if (!expect(!passthrough.consumed && passthrough.textToInsert.empty() &&
                        passthrough.followUpKey == FollowUpKey::none,
                    "passthrough action must not consume or inject")) {
            return false;
        }
    }

    // Esc MUST still be swallowed even when hasSpeech == false.
    if (!expect(controller.shouldSwallowControlKey(ControlKey::escape),
                "Esc must always be swallowed in listening stage")) {
        return false;
    }

    // Simulate speech -> test Space (deterministic trailing space, no leading space).
    (void)controller.simulateSpeech();
    const auto spaceAction = controller.handleControlKey(ControlKey::space);
    if (!expect(spaceAction.consumed && spaceAction.textToInsert == "Hello from mesharet " &&
                    spaceAction.followUpKey == FollowUpKey::none && !controller.hasSpeech(),
                "Space must append exactly one trailing space and reset hasSpeech")) {
        return false;
    }

    // Simulate speech -> test Shift+Enter.
    (void)controller.simulateSpeech();
    const auto shiftEnterAction = controller.handleControlKey(ControlKey::shiftEnter);
    if (!expect(
            shiftEnterAction.consumed && shiftEnterAction.textToInsert == "Hello from mesharet" &&
                shiftEnterAction.followUpKey == FollowUpKey::shiftEnter && !controller.hasSpeech(),
            "Shift+Enter must insert text + followUp Shift+Enter")) {
        return false;
    }

    // Simulate speech -> test Tab (no trailing space).
    (void)controller.simulateSpeech();
    const auto tabAction = controller.handleControlKey(ControlKey::tab);
    if (!expect(tabAction.consumed && tabAction.textToInsert == "Hello from mesharet" &&
                    tabAction.followUpKey == FollowUpKey::tab && !controller.hasSpeech(),
                "Tab must insert text without trailing space + followUp Tab")) {
        return false;
    }

    // Simulate speech -> test Arrow commit keys (Up, Down, Left, Right).
    const std::pair<ControlKey, FollowUpKey> arrowCases[] = {
        {ControlKey::arrowUp, FollowUpKey::arrowUp},
        {ControlKey::arrowDown, FollowUpKey::arrowDown},
        {ControlKey::arrowLeft, FollowUpKey::arrowLeft},
        {ControlKey::arrowRight, FollowUpKey::arrowRight},
    };
    for (const auto& [arrowControl, expectedFollowUp] : arrowCases) {
        (void)controller.simulateSpeech();
        const auto arrowAction = controller.handleControlKey(arrowControl);
        if (!expect(arrowAction.consumed && arrowAction.textToInsert == "Hello from mesharet" &&
                        arrowAction.followUpKey == expectedFollowUp && !controller.hasSpeech(),
                    "Arrow key with speech must insert text + followUp Arrow and reset")) {
            return false;
        }
    }

    // Simulate speech -> Backspace discards utterance and resets hasSpeech.
    (void)controller.simulateSpeech();
    const auto backspaceAction = controller.handleControlKey(ControlKey::backspace);
    if (!expect(backspaceAction.consumed && backspaceAction.textToInsert.empty() &&
                    !controller.hasSpeech() && controller.currentStage() == Stage::listening,
                "Backspace with speech must discard and stay in listening")) {
        return false;
    }

    // Command-Line mode: Enter inserts text ONLY (does not pass Enter through).
    (void)controller.setMode(DictationMode::commandLine);
    (void)controller.simulateSpeech();
    const auto cliEnterAction = controller.handleControlKey(ControlKey::enter);
    if (!expect(cliEnterAction.consumed && cliEnterAction.textToInsert == "Hello from mesharet" &&
                    cliEnterAction.followUpKey == FollowUpKey::none && !controller.hasSpeech(),
                "Enter in Command Line mode must hold Enter back")) {
        return false;
    }

    // Esc exits listening mode -> Stage 0 idle.
    const auto escAction = controller.handleControlKey(ControlKey::escape);
    return expect(escAction.consumed && escAction.nextStage == Stage::idle &&
                      !escAction.hudVisible && controller.currentStage() == Stage::idle,
                  "Esc must exit listening stage and hide HUD");
}

[[nodiscard]] bool testMouseAndFocusSafetyNet() {
    using mesharet::core::InteractionConfig;
    using mesharet::core::InteractionController;
    using mesharet::core::Stage;

    InteractionController controller(InteractionConfig{
        .staticTestText = "Hello from mesharet",
        .startWithSimulatedSpeech = false,
    });
    (void)controller.enterListening();

    // Same-window click with hasSpeech == false & empty pipeline: allowed, stays in Stage 1.
    const auto allowedClick = controller.handleSameWindowClick(false);
    if (!expect(!allowedClick.consumed && allowedClick.textToCopyToClipboard.empty() &&
                    allowedClick.nextStage == Stage::listening &&
                    controller.currentStage() == Stage::listening,
                "same-window click without speech/pipeline must stay listening")) {
        return false;
    }

    // Same-window click with hasSpeech == true: safety net copies to clipboard, resets hasSpeech,
    // stays in Stage 1.
    (void)controller.simulateSpeech();
    const auto pendingSpeechClick = controller.handleSameWindowClick(false);
    if (!expect(pendingSpeechClick.consumed &&
                    pendingSpeechClick.textToCopyToClipboard == "Hello from mesharet" &&
                    !controller.hasSpeech() && controller.currentStage() == Stage::listening,
                "same-window click with speech must copy to clipboard and stay listening")) {
        return false;
    }

    // Same-window click with active pipeline: cancels pipeline and copies to clipboard.
    const auto busyPipelineClick = controller.handleSameWindowClick(true);
    if (!expect(busyPipelineClick.consumed && busyPipelineClick.cancelPendingPipeline &&
                    busyPipelineClick.textToCopyToClipboard == "Hello from mesharet" &&
                    controller.currentStage() == Stage::listening,
                "same-window click during active pipeline must cancel pipeline and copy")) {
        return false;
    }

    // Cross-window switch with no pending speech/pipeline: immediately exits Stage 1, hides HUD.
    const auto cleanSwitch = controller.handleWindowSwitch(false);
    if (!expect(cleanSwitch.consumed && cleanSwitch.textToCopyToClipboard.empty() &&
                    cleanSwitch.nextStage == Stage::idle && !cleanSwitch.hudVisible &&
                    controller.currentStage() == Stage::idle,
                "clean window switch must exit listening and hide HUD")) {
        return false;
    }

    // Cross-window switch with pending speech: copies to clipboard, temporary alert HUD, exits.
    (void)controller.enterListening();
    (void)controller.simulateSpeech();
    const auto speechSwitch = controller.handleWindowSwitch(false);
    return expect(speechSwitch.consumed &&
                      speechSwitch.textToCopyToClipboard == "Hello from mesharet" &&
                      speechSwitch.nextStage == Stage::idle && speechSwitch.hudVisible &&
                      speechSwitch.hudTemporaryAlert && controller.currentStage() == Stage::idle,
                  "window switch with pending speech must rescue to clipboard, alert, and exit");
}

[[nodiscard]] bool testDoubleEnterSafety() {
    using mesharet::core::ControlKey;
    using mesharet::core::FollowUpKey;
    using mesharet::core::InteractionConfig;
    using mesharet::core::InteractionController;

    InteractionController controller(InteractionConfig{
        .staticTestText = "Hello from mesharet",
        .doubleEnterSafety = true,
        .startWithSimulatedSpeech = true,
    });
    (void)controller.enterListening();

    const auto firstEnter = controller.handleControlKey(ControlKey::enter);
    if (!expect(firstEnter.consumed && firstEnter.textToInsert == "Hello from mesharet" &&
                    firstEnter.followUpKey == FollowUpKey::none && !controller.hasSpeech(),
                "Double-Enter 1st Enter must insert text only")) {
        return false;
    }

    if (!expect(controller.shouldSwallowControlKey(ControlKey::enter),
                "Double-Enter must swallow 2nd Enter while awaitingSecondEnter")) {
        return false;
    }

    const auto secondEnter = controller.handleControlKey(ControlKey::enter);
    return expect(secondEnter.consumed && secondEnter.textToInsert.empty() &&
                      secondEnter.followUpKey == FollowUpKey::enter,
                  "Double-Enter 2nd Enter must pass Enter through");
}

} // namespace

int main() {
    try {
        if (!testGreetingAndVersion()) {
            return EXIT_FAILURE;
        }
        if (!testHasSpeechAndControlKeys()) {
            return EXIT_FAILURE;
        }
        if (!testMouseAndFocusSafetyNet()) {
            return EXIT_FAILURE;
        }
        if (!testDoubleEnterSafety()) {
            return EXIT_FAILURE;
        }

        std::println("PASS: mesharetCore v{} (commit {})", mesharet::core::versionInfo::version,
                     mesharet::core::versionInfo::gitCommit);
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::fputs("FAIL: unhandled exception: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputc('\n', stderr);
        return EXIT_FAILURE;
    } catch (...) {
        std::fputs("FAIL: unhandled unknown exception.\n", stderr);
        return EXIT_FAILURE;
    }
}
