#include "EQSuggestControls.h"

#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ReducedMotion.h"

namespace synth::ui {

EQSuggestControls::EQSuggestControls() {
    bar.setVisible(false);
    barFade.onFrame = [this] {
        if (onBarRoomChanged)
            onBarRoomChanged();
    };
}

void EQSuggestControls::showBar(bool shown) {
    if (shown == barFade.isShown())
        return;
    if (!shown && bar.hasKeyboardFocus(true))
        button.grabKeyboardFocus();
    barFade.setShown(shown);
    if (onBarRoomChanged)
        onBarRoomChanged();
}

int EQSuggestControls::barRoom() const {
    if (!bar.isVisible())
        return 0;
    return motionMs(1.0, 0.0) > 0.0 ? juce::roundToInt((float)kBarRoom * barFade.progress()) : kBarRoom;
}

void EQSuggestControls::release() {
    button.onClick = nullptr;
    button.onStateChange = nullptr;
    synth::testmode::setStateProvider(button, [](juce::DynamicObject&) {});
    bar.onAmount = nullptr;
    bar.onHear = nullptr;
    bar.onDismiss = nullptr;
    bar.onApply = nullptr;
    showBar(false);
    button.show(EQSuggestState::Idle, 0.0);
    button.setBlocked({});
    button.step(0.0, false);
}

} // namespace synth::ui
