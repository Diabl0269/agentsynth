#pragma once

namespace synth {
class AutomationRecorder;
namespace midi {
class RemoteEngine;
}
namespace ui {
class TimelinePanelComponent;
}
} // namespace synth

/** Joins the recorder's hand-on-a-knob state to what feeds it and what shows it: MIDI Remote yields to another hand and
 *  reports how long a knob has been still, a held arrow key keeps its hold, and the automation lanes read the state on
 *  the playhead's frames. Every reference must outlive the others' use of it (MainComponent owns all three). */
void wireHandOnLane(synth::AutomationRecorder& recorder, synth::midi::RemoteEngine& remote,
                    synth::ui::TimelinePanelComponent& timeline);
