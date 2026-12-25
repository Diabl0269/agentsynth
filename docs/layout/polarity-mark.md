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
| XY pad axis | the strip names the axis (`Y ↑ Pan` above the plot, `X → Cutoff` below it); readout `X 0.50  Y 0.80` | also a dashed line through the plot's middle and a small `0`, in the muted text colour; that axis reads -1..1 |
| Output jack | the name | a `±` (10 px, semibold, text colour) between the name and the dot; the name moves 11 px left to make room (`PolarityJackMark.h`) |

## What a screen reader hears

| Thing | Unipolar | Bipolar |
|---|---|---|
| Knob or fader | "Cutoff, 60 %" | "Pan, bipolar, -30 %" (the title gains ", bipolar"; the value is the signed readout) |
| Output jack | "Cutoff output, 0 to 1" | "Pan output, bipolar, -1 to +1" |
| LFO jack | "CV output, 0 to 1" | "CV output, bipolar, -1 to +1" |
| XY pad | "XY pad Cutoff 0.60, Pan 0.35" | "XY pad Cutoff 0.60, Pan bipolar -0.30" (the drawn readout is `X 0.60  Y -0.30`) |
| Polarity chip | "Cutoff polarity Uni" | "Pan polarity Bi" |

## Flipping it

Each Macros control carries a polarity chip that reads **Uni** (outlined) or **Bi** (lit) and flips the controller
with one click; the two words cross-fade with the fill (undo and redo too; Reduce Motion shortens it, Animations Off
lands it). It is never on the jack, where a press starts a cable. It is a pill hanging from the bottom of the knob's dial
above its value, or under a fader's value (plain text on the card, with no box behind it or the chip). On an XY pad it
is never over the plot: the pad grows an axis strip above the plot (Y) and below it (X), 156 px in all, and each chip
sits at its strip's right end, the axis's name cut short before it, so the cursor never passes under a chip. A press on a
strip or the readout moves nothing. A pad that is not on a Macros knob has no strips and stays 120 px.

A right-click on the chip is a right-click on its control: it opens the control's menu and flips nothing. The menu's first
item, **Edit controller...**, sets the polarity too, beside the name, look and curve
([a controller's settings](macro-controller-settings.md)).

With the control focused, **U** (`cardTogglePolarity`) does the same, on a pad for the X axis; **Shift+U**
(`cardTogglePolarityY`) flips a focused pad's Y axis. Both are rebindable and listed in the command palette. The chip is
not a Tab stop, so the bank's Tab walk is unchanged; its tooltip says Unipolar or Bipolar and names its own key. A folded
macro's face carries the same chips, and its controls follow them as on the module card: the centre mark, the signed
value and the name. The LFO's own Bipolar pill in its mode row is a labelled mode toggle and keeps
its name.
The other ways in are Edit Layout's per-control Uni | Bi switch, or **Bipolar** in the control's right-click menu (ticked while on; on an XY
pad, in each axis's submenu). Shift+F10 opens the same menu on a focused knob, fader, XY pad or button. All of them write
through `BuiltInCardLayoutSource::setMacroKnob`, one undo step, and the card is not rebuilt, so undo and redo fade the
mark the same way.

## Motion

`PolarityMarks` (owned by the card's `CardBody`: one for the card's module, or on a face one per member it draws) listens to the switches and fades each output's mark over 150 ms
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
- `PolarityChip.*` (the chip), `CardXYPad::showAxisStrips` (the pad's strips), `xyPadHeight` (the measured height).
- Tests: `Tests/UI/Theme/BipolarMarkPaintTests.cpp`, `Tests/UI/Graph/CardBody/PolarityMarkTests.cpp`
  (which also runs the chip, U and undo on every card body host).
- Scenarios: `Tools/ui-verify/scenarios/macros-bipolar-*.yaml` (Row, Grid, Faders and XY flips, undo, the keyboard
  path, the four themes, a load), on the `macros-polarity.agsproj` fixture.
