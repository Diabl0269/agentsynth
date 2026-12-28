# Factory Preset Positions

Factory preset module positions follow a fixed column and row grid, authoritative in
`Source/PresetManager.cpp`. They are hand-placed coordinates, not an `autoArrange` result — see
[layout](layout.md#auto-arrange) for the algorithm that arranges a live patch.

**The column x-positions are not uniformly strided.** They reflect actual module widths plus a
clear gap of at least 12 px:

| Column | x | Contents |
|---|---|---|
| Col 0 | 10 | IO nodes, Sequencer, MIDI Keyboard |
| Col 1 | 350 | Oscillator |
| Col 2 | 830 | Filter |
| Col 3 | 1190 | VCA |
| Col 4 | 1490 | FX chain (Distortion / Delay / Reverb) |
| Col 5 | 1490 and up | Audio Output (right of the last column) |

The stride between columns follows the card widths, **not** the uniform 360 px that auto-arrange advances a
single-width column by. The two are separate concepts.

| Row | y | Contents |
|---|---|---|
| Signal row | 10 | Osc, Filter, VCA, FX chain (Delay 445 and Reverb 820 under Distortion) |
| Sequencer and modulator row | 626 | Sequencer, Amp Env, Filter Env, ADSR, LFO |
| Keyboard row | 1270 | MIDI Keyboard (1210 in Poly Pad, which has no Sequencer) |

## Sequencer-adjacent envelopes

The envelopes in the modulator row stand right of the Sequencer, whose right edge is 570 at
`kDoubleWidth` = 560 (see [module-card](module-card.md#width-buckets)): **Amp Env** at x = **614** (584 in Poly
Pad) and **Filter Env** at x = **1050**. `E2EWorkflowTest.AllPresetsLoadWithoutOverlapAsAuthored` measures the real
cards; `Tests/Project/PresetManagerTests.cpp` checks the same data against estimated sizes.

## Poly Pad routing

The Poly Pad factory preset routes **Amp Env to the VCA's per-voice CV** (PolyBus, VCA ports 8-15)
only. There is **no** Amp Env to Osc Level (ch12) DirectCV connection in this preset.
