# A hand on a lane's knob

Turn a parameter whose lane is in Read while the song plays and your hand wins: the lane steps aside, and after you let go
it waits a moment and glides back ([the rule and its threads](../architecture/timeline.md)). The lane shows it:

- the value readout shows the hand's value in the hand colour, then the gliding value, until the lane has the knob again;
- a hand replaces the picture in the Read chip, and a dashed line crosses the band at the hand's height;
- both fade in over 160 ms (`FadeVisibility::kFadeInMs`) and go down with the sound's own glide; under Reduce Motion they
  switch at once. The sound glides either way, so it never clicks. After a glide the line fades
  out on the lane's value; after a stop, where the hand was;
- the header's description, the chip's tooltip and the readout's name say the same in words. The words change with the
  state, never per frame, so a screen reader is not flooded.

Only a Read lane shows it, and only while the song plays. In Touch, Latch and Write the hand is the take. Nothing is ever
written into a Read lane.

The state is the engine's: `TimelineAutomationLanes::tickHands` asks `handProbe` (the app wires it to
`AutomationRecorder::handOnLane` in `HandOnLaneWiring.cpp`) on the playhead's own frames and on the transport poll. There is
no timer and no second calculation of the value in the UI. `LaneHandMark` holds the strength of the mark and `LaneHandLine`
the dashed line, a child of the lane's editor that takes no clicks; the hand colour is `laneHandColour`, the theme's warning
colour made readable on a lane. In [test mode](../development/test-mode.md) `laneHandLine` reports `phase`
(`none`, `held`, `waiting`, `gliding`), `amount` and `value` once a hand has been on the lane. Tests:
`AutomationLanesHandMarkTests.cpp`, `HandOnLaneAppTests.cpp`; scenarios `hand-on-lane-*.yaml`.

## The wait

"Automation: take the knob back after" in Settings > Preferences (Timeline; `HandWaitSetting.h`, user setting
`automationHandWaitSeconds`) is how long the lane waits after the knob stopped moving: 0 to 2 seconds, 0.25 to start with.
It applies at once, while the song plays too: `MainComponent::applyTimelineTransportPreferences` hands it to
`AutomationRecorder::setHandLingerMs`. An empty field goes back to the stored value. The 0.3 second glide after the wait is
fixed. At 0 a knob you let go of glides back at once; an arrow key and a wheel notch still keep the knob for the shortest
hold (120 ms), and a MIDI knob until it has been still for 250 ms, or the lane would take back every
step. Command palette: the row of the same name opens Preferences.
