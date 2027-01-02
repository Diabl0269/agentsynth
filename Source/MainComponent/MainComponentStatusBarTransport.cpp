// MainComponentStatusBarTransport.cpp -- wiring for the status bar's Play, Record, Loop and Metronome buttons.
#include "MainComponent/MainComponentStatusBarTransport.h"

#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "ShortcutManager/AppCommands.h"
#include "Transport/TransportService.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace {
// The key action behind each button, in StatusBarComponent::transportActionIds() order: play's key is the
// long-standing "togglePlayback", while MIDI and the menus know it as "transportTogglePlayStop".
constexpr const char* kKeyActions[] = {"togglePlayback", "transportRecord", "transportToggleLoop",
                                       "transportToggleMetronome"};
constexpr const char* kTooltips[] = {"Play / Stop", "Record", "Loop", "Metronome, right-click for options"};
constexpr const char* kNoLoopRange = "Set a loop range first: drag along the top of the timeline's ruler";

void paintMarks(MainComponent& owner, juce::Graphics& g, const juce::String& actionId, juce::Rectangle<int> bounds) {
    const auto state = owner.getTimelinePanel().getTransportBar().getMidiLearnState(actionId);
    const auto& colours = synth::theme::themeOf(owner.getStatusBar()).colors;
    if (state.label.isNotEmpty())
        synth::ui::midilearn::paintMidiMappedBadge(g, bounds, colours.midiMapped);
    if (state.armed)
        synth::ui::midilearn::paintMidiLearnArmedOutline(g, bounds, colours.accent, state.armedSinceMs);
}
} // namespace

void MainComponentStatusBarTransport::wire(MainComponent& owner) {
    auto& bar = owner.getStatusBar();
    const auto invoke = [&owner](juce::CommandID command) {
        return [&owner, command] { owner.getCommandManager().invokeDirectly(command, false); };
    };
    bar.getRecordButton().onClick = invoke(AppCommands::transportRecord);
    bar.getLoopButton().onClick = invoke(AppCommands::transportToggleLoop);
    bar.getMetronomeButton().onClick = invoke(AppCommands::transportToggleMetronome);
    bar.onTransportContextMenu = [&owner](const juce::String& actionId, juce::Component& button) {
        owner.getTimelinePanel().getTransportBar().showActionMenu(actionId, button);
    };
    bar.onTransportPressed = [&owner] {
        if (auto& hook = owner.getTimelinePanel().getTransportBar().onPressedByMouse)
            hook();
        // The timeline is closed, so no editor took them: the window takes the keys back from the button.
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (dynamic_cast<juce::Button*>(focused) != nullptr)
            owner.grabKeyboardFocus();
    };
    bar.paintTransportOverlay = [&owner](juce::Graphics& g, const juce::String& actionId, juce::Rectangle<int> bounds) {
        paintMarks(owner, g, actionId, bounds);
    };
    bar.readTabKey = [&owner](const juce::KeyPress& key) {
        return synth::ui::focusCycleDirection(key, &owner.getShortcutManager());
    };
    refreshTooltips(owner);
}

void MainComponentStatusBarTransport::sync(MainComponent& owner) {
    auto& statusBar = owner.getStatusBar();
    auto& bar = owner.getTimelinePanel().getTransportBar();
    auto& transport = owner.getAudioEngine().getTransport();
    // An offline render drives the transport for itself: what it does to the loop is not the user's.
    const bool loop = transport.isDisplayHeld() ? statusBar.getLoopButton().getToggleState()
                                                : transport.getDocumentState().loopEnabled;
    // Record and Metronome from the bar's own buttons, which are kept current while the panel is closed; Loop from the
    // transport, because the bar's Loop light only follows while the panel shows.
    statusBar.setRecordWaiting(bar.isRecordingWaiting());
    statusBar.updateTransportSwitches(bar.getRecordButton().getToggleState(), loop,
                                      bar.getMetronomeButton().getToggleState());

    bar.refreshMidiLearnBadges();
    bool relabelled = false;
    for (const char* actionId : StatusBarComponent::transportActionIds()) {
        const auto state = bar.getMidiLearnState(actionId);
        relabelled = statusBar.updateTransportMark(actionId, state.label, state.armed) || relabelled;
    }
    if (relabelled)
        refreshTooltips(owner);
}

void MainComponentStatusBarTransport::syncAfterClick(MainComponent& owner) {
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(&owner)] {
        if (safe != nullptr)
            sync(*safe);
    });
}

void MainComponentStatusBarTransport::toggleLoop(MainComponent& owner) {
    auto& transport = owner.getAudioEngine().getTransport();
    const bool wasLooping = transport.getDocumentState().loopEnabled;
    owner.getTimelinePanel().getTransportBar().getLoopButton().triggerClick();
    // Button::triggerClick() posts its click, so the answer exists one message later.
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(&owner), wasLooping] {
        if (safe == nullptr)
            return;
        sync(*safe);
        auto& now = safe->getAudioEngine().getTransport();
        const auto doc = now.getDocumentState();
        if (!wasLooping && !doc.loopEnabled && !now.isDisplayHeld() &&
            doc.loopEndBeat - doc.loopStartBeat < synth::TransportService::kMinLoopLengthBeats)
            safe->getStatusBar().showMessage(kNoLoopRange);
    });
}

void MainComponentStatusBarTransport::refreshTooltips(MainComponent& owner) {
    auto& statusBar = owner.getStatusBar();
    auto& bar = owner.getTimelinePanel().getTransportBar();
    const auto& ids = StatusBarComponent::transportActionIds();
    for (int i = 0; i < StatusBarComponent::kTransportButtonCount; ++i) {
        auto* button = statusBar.getTransportButtonFor(ids[(size_t)i]);
        const auto key =
            ShortcutManager::keyPressToDisplayString(owner.getShortcutManager().getBinding(kKeyActions[i]));
        button->setTooltip(synth::ui::midilearn::tooltipWithMidiMapping(
            synth::ui::formatShortcutHint(kTooltips[i], key), bar.getMidiLearnState(ids[(size_t)i]).label));
    }
}
