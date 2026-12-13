# The bipolar mark

A source whose polarity is the user's own switch shows that switch on its control and on its jack, so a Bi controller
reads as "swings both ways" without opening Edit Layout. Two sources count: each Macros controller (its own `Bipolar`)
and the LFO (its `Bipolar`, which is on by default). A source whose range is fixed by its kind (an oscillator, an
envelope) never shows a mark: `ModuleBase::isModSourceBipolar()` answers "bipolar" for a whole module by default, so
the mark asks `synth::switchablePolarity` (`Source/UI/Graph/CardBody/PolarityMarks.h`), which knows only the two
switches.

## What it looks like

| Where | Unipolar | Bipolar |
|---|---|---|
| Knob (every style) | the arc grows from the sweep's start | the arc grows from 12 o'clock, and a short tick in the text colour crosses the top of the track there. A symmetric range keeps its own centred arc and gets no tick. Ring and Analog cross-fade between the two pictures, since their zero LED and their -5 / 0 / +5 scale would switch in one frame |
| Value readout | `60 %` | signed, `(pos * 2 - 1) * 100`: `-30 %`; typed text reads back the same way |
| Fader (every fader style) | fills from the bottom (left) | fills from the middle to the cap, Analog's dots light between the two, and a short notch in the text colour sits either side of the slot at the middle |
| XY pad axis | | a dashed line through the plot's middle and a small `0`, in the muted text colour |
| Output jack | the name | a `±` (10 px, semibold, text colour) between the name and the dot; the name moves 11 px left to make room (`PolarityJackMark.h`) |

## What a screen reader hears

| Thing | Unipolar | Bipolar |
|---|---|---|
| Knob or fader | "Cutoff, 60 %" | "Pan, bipolar, -30 %" (the title gains ", bipolar"; the value is the signed readout) |
| Output jack | "Cutoff output, 0 to 1" | "Pan output, bipolar, -1 to +1" |
| LFO jack | "CV output, 0 to 1" | "CV output, bipolar, -1 to +1" |
| XY pad | "XY pad Cutoff 0.60, Pan bipolar -0.30" (the drawn readout leaves "bipolar" out) | |

## Flipping it

The **Bi** chip on each Macros control (a pill hanging from the bottom of the knob's dial above its value, under a fader's value (plain text on the card, with no box behind it or the chip), on an XY pad's
bottom edge for X and left edge for Y) lights while the controller is bipolar and flips it with one click; it is never on
the jack, where a press starts a cable. With the control focused, **U** (`cardTogglePolarity`, rebindable, also in the
command palette) does the same: on a pad, for the X axis. The chip is not a Tab stop, so the bank's Tab walk is
unchanged; its tooltip names the bound key. The LFO's own Bipolar pill in its mode row is the same affordance there.
The other ways in are Edit Layout's per-control Uni | Bi switch, or **Bipolar** in the control's right-click menu (ticked while on; on an XY
pad, in each axis's submenu). Shift+F10 opens the same menu on a focused knob, fader, XY pad or button. All of them write
through `BuiltInCardLayoutSource::setMacroKnob`, one undo step, and the card is not rebuilt, so undo and redo fade the
mark the same way.

## Motion

`PolarityMarks` (owned by the card's `CardBody`) listens to the switches and fades each output's mark over 150 ms
`easeOutCubic`: the knob's arc origin moves from the start to 12 o'clock while the tick, the fader's fill origin and
notches, the pad's zero line and the jack's `±` fade, all from the same value, so the knob and its jack move as one.
Reduce Motion: 80 ms linear. Animations Off or a card not on screen: at once. A flip mid-fade continues from what is on
screen. A card being built (a project load, a layout preset) shows its marks at once; the words follow the switch at
once.

## Where it lives

- `Source/UI/Theme/BipolarMark.h`: the control's `bipolarMark` property (0..1) the painters read.
- `KnobPainter.h` (`paintKnobWithBipolarMark`, `bipolarCentreTick`) and `AppLookAndFeelFader.h` (`State::bipolarMark`,
  `fillOrigin`, `centreNotches`).
- `Source/UI/Graph/CardBody/PolarityMarks.*`, `CardBodyConditions.cpp`, `PolarityMenuItem.*`.
- `Source/UI/Graph/ModuleComponent/PolarityJackMark.*`; the jack names in `ModuleComponentAccessibility.cpp`.
- Tests: `Tests/UI/Theme/BipolarMarkPaintTests.cpp`, `Tests/UI/Graph/CardBody/PolarityMarkTests.cpp`.
- Scenarios: `Tools/ui-verify/scenarios/macros-bipolar-*.yaml` (Row, Grid, Faders and XY flips, undo, the keyboard
  path, the four themes, a load), on the `macros-polarity.agsproj` fixture.
