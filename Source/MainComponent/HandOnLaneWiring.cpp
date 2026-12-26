#include "HandOnLaneWiring.h"

#include "MidiRemote/RemoteEngine/RemoteEngine.h"
#include "Timeline/AutomationRecorder.h"
#include "Timeline/HandOnLane.h"
#include "UI/Layout/KeyGlide/KeyGlideHost.h"
#include "UI/Layout/PointerState.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

void wireHandOnLane(synth::AutomationRecorder& recorder, synth::midi::RemoteEngine& remote,
                    synth::ui::TimelinePanelComponent& timeline) {
    // MIDI Remote yields as a second mouse would, but only to a gesture that is open now. The recorder's claim also
    // covers the wait after a gesture, and yielding to that dropped the next message of the very knob that is waiting.
    remote.setParameterClaimedPredicate(
        [&recorder](const juce::AudioProcessorParameter* param) { return recorder.isGestureActiveOn(param); });
    remote.setStillGestureHook([&recorder](const juce::AudioProcessorParameter* param, double stillMs) {
        recorder.creditStillness(param, stillMs);
    });
    recorder.setStepKeyDownPredicate([keys = synth::ui::makeDefaultKeyGlideHost()] {
        for (const int arrow :
             {juce::KeyPress::upKey, juce::KeyPress::downKey, juce::KeyPress::leftKey, juce::KeyPress::rightKey})
            if (keys.isArrowDown(arrow))
                return true;
        return synth::ui::isKeyDown(juce::KeyPress::pageUpKey) || synth::ui::isKeyDown(juce::KeyPress::pageDownKey);
    });
    timeline.getAutomationLanes().handProbe = [&recorder](synth::LaneId lane, synth::HandOnLane& out) {
        return recorder.handOnLane(lane, out);
    };
}
