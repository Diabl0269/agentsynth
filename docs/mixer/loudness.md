# Master loudness (LUFS)

How loud the mix sounds, next to how high it peaks. The two readouts on the Master column, the number the Export Audio
dialog shows, and the meter under both. Peaks and their scale are [`docs/mixer/meters.md`](meters.md).

## What the numbers are

`synth::LoudnessMeter` (`Source/Mixer/LoudnessMeter.{h,cpp}`) measures one or two channels the way ITU-R BS.1770-4 and
EBU R128 do:

| Number | Covers | Gated | Where it shows |
|--------|--------|-------|----------------|
| Momentary | the last 400 ms | no | the "Last 3 s" readout's screen-reader text |
| Short-term | the last 3 s | no | "Last 3 s" |
| Integrated | everything counted since the last start or reset | -70 LUFS absolute, then 10 LU under the mean of what passed | "Whole song", the export dialog |

- **K-weighting is derived for the sample rate in use** (a high shelf, then a low cut), not a 48 kHz table, so a tone reads
  the same at 44.1, 48 and 96 kHz.
- **Steps of 100 ms.** A 400 ms block is four steps and one starts every step (75% overlap). The windows re-sum their steps
  every time, so rounding never builds up over a long session.
- **The integrated number is a histogram**, a block count and an energy sum per 0.1 LU from -70 to +10 LUFS. Its size is
  fixed, so a song of any length costs the same and `process()` never allocates, locks or grows. The mean inside the gate
  is exact; only which bin the relative gate cuts at is rounded.
- **Silence, or too little signal for one block, reads "-inf".** A window reads low until it is full: short-term needs 3 s
  of sound to settle.

## Where the live number is measured

`synth::MasterLoudness` (`Source/Mixer/MasterLoudness.{h,cpp}`) owns the live meter. `AudioEngine::renderPass` feeds it in
one place, right where the output meter latches: after the whole graph (so after the Master inserts), before the direct
outs, the metronome click and the master-mute zero-fill. That is always the sound leaving the master chain; the peak
column's own switch between two sources ([meters](meters.md#the-master-meter-and-master-inserts)) does not apply. A mono
mix that the engine copies onto both speakers is measured on both sides, as it is heard.

**A read consumes nothing.** The three numbers are latest-value atomics, unlike the peak latch, so the mixer, its mirror
view and test mode all show the same number.

**The whole-song number:**

- starts over when the transport starts, counts only while it rolls, and holds after Stop;
- keeps counting through a loop wrap, which is still the same roll;
- starts over on a reset at any time. A reset is a counter the audio thread catches up with at its next pass; `read()`
  already answers "-inf" while one is on its way, so the readout clears at once, also with no device running.

Short-term and momentary run all the time, so playing a synth with the transport stopped reads there too.

**An offline render never touches it.** A bounce, stem export or freeze runs through the same `renderPass`, so each holds a
`MasterLoudnessSuspendGuard` for its lifetime: nothing is measured, and what the readouts showed before is still there after.

## The readouts

`MixerLoudnessReadouts` (`Source/UI/Mixer/MixerLoudnessReadouts.{h,cpp}`) sits on the Master column in the row where a strip
has its pan knob, which Master leaves empty, so no fader, meter or readout line moves. Two cells side by side, "Last 3 s" and
"Whole song", each a [value field](value-fields.md) under a small label. The number carries its unit ("-14.2 LUFS"),
because next to a peak in dB a bare "-14.2" would read as a level.

- **Follows the panel's 10 Hz meter poll**, no timer of its own. A number eases to the next one; to or from "-inf", after a
  reset and under Reduce Motion it lands at once.
- **Click "Whole song"** to start it over. Option/Alt-click either readout, or the toolbar's Reset Meters, resets every
  meter of the mixer and this number.
- **Too little room.** `mixerLoudnessBounds` decides from the row alone: labels and fields; then the fields alone once the row
  is under 27 px; then nothing, at the height where a strip hides its pan. A field too narrow for the unit drops the unit
  for every number, so the text never changes shape while it runs. A field is never drawn cut.
- **Test mode** reads `getState` of `masterLoudness`: `shortTermLufs`, `integratedLufs`, `momentaryLufs`, the measured numbers
  rather than the easing ones, with -70 for silence.

### Keyboard

- **Down** on the focused Master column walks its inserts, then "Last 3 s", then "Whole song"
  ([row keys](panel.md#keyboard-walk-through-the-send-and-insert-rows)); **Return** on "Whole song" starts it over. B, Delete, Left/Right
  and Option+arrows do nothing there. When the row hides, the keys move to another row or back to the column.
- **Ctrl+U** (Ctrl+Alt+U on Windows and Linux; `mixerResetLoudness`, rebindable) resets it from anywhere. With the mixer
  closed a toast says so. The readout's tooltip names the key.
- A screen reader reads each number with its name; the spoken value follows about once a second.

## The exported file

After an export the dialog's finished page shows **"Loudness: -14.2 LUFS"**: the integrated loudness of the samples in the
file. `BounceSession` runs its own `LoudnessMeter` over every block it writes, tail included, and clamps to full scale first
where the file does (all but 32-bit float WAV). `BounceResult::integratedLufs` is empty when there was too little signal, and the page then says
"Loudness: too quiet or too short to measure". It is hidden while rendering and after a failed or cancelled
export. A stem export shows none: it writes many files, and a stem's loudness on its own says little about the mix.

## Test coverage

| File | Covers |
|------|--------|
| `Tests/Mixer/LoudnessMeterTests.cpp` | a 997 Hz sine at known levels within 0.1 LU at 44.1, 48 and 96 kHz, mono and stereo; both gates; any block size gives the same numbers; windows, reset and rate changes; no allocation in `process()` |
| `Tests/Engine/MasterLoudnessTests.cpp` | the tap; start, loop wrap, stop, restart; a reset across threads and with no device; a read consumes nothing; a bounce and a stem export leave the live number alone; the bounce's own number against the file it wrote |
| `Tests/UI/Mixer/MixerLoudnessReadoutsTests.cpp` | easing, silence, Reduce Motion, clicks, tooltips, screen-reader values; whole or gone at every column size in all four themes; the painted labels |
| `Tests/UI/Mixer/MixerLoudnessKeyboardTests.cpp` | the rows, Return, the keys that must do nothing, a panel that gets too short, the reset key, Reset Meters |
| `Tests/UI/Chrome/ExportAudioDialogTests.cpp` | the finished page's loudness line: number, too quiet, failed, stems, a second export |
