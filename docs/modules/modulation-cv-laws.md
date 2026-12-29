# Modulation CV laws

`ModuleBase::cvForModulatedValue(param, base, value)` answers: what CV on `param`'s modulation input moves it from
`base` to `value`? Code that writes modulation to match a wanted value (a lane's
[Create custom LFO](../timeline/automation.md#create-custom-lfo-from-a-range)) asks it instead of assuming knob travel.

The default is `normalised(value) - normalised(base)`, the inverse of
[`modulateNormalised`](modulation.md#cv-in-normalised-units), skew included. A module whose input follows another law
overrides it with the exact inverse; the shared forms are in `Source/Modules/ModulationLaws.h`. The answer is not
clamped: a result beyond -1..1 means one cable at full depth cannot reach that far.

| Module | Knob | +1 of CV moves it |
| --- | --- | --- |
| Filter | Cutoff | exponentially, `base * (20000 / base) ^ cv` up, `base * (20 / base) ^ -cv` down |
| Parametric EQ | bell band Freq | the same sweep between the band's limits |
| Parametric EQ | bell band Gain | 24 dB |
| Oscillator, Wavetable | Octave / Coarse | 4 octaves / 12 semitones |
| Oscillator, Wavetable | Fine, Detune | 100 cents |
| Oscillator, Wavetable | Pan | 1.0 |
| Sampler | Fine | 100 cents |
| Drum Kit | group Level, Tune, Decay | the whole range of a pad's own knob (wider than the group knob's for Decay) |
| Chorus / Phaser | Rate | 5 Hz / 10 Hz |
| Distortion / Ring Modulator | Drive | 10 / 4 |
| Bitcrusher | Rate / Depth | 25 / 12 |
| Sample and Hold | Rate | 4 octaves (a factor of 16) |
| Sample and Hold | Threshold, Offset | 1.0 |
| Attenuverter / Comparator / Noise | Amount / Threshold / Color | 1.0 |

Where a knob's range is wider than the figure (Coarse spans 24 semitones, an EQ gain 48 dB), one cable cannot cover all
of it from either end.

A new module whose modulation input does not go through `modulateNormalised` overrides `cvForModulatedValue` in the
same change, next to the law, and adds its row here.
