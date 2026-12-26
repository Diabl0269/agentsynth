# The EQ curve thumbnail

Part of the [mixer panel](panel.md).

When a strip's insert chain contains a Parametric EQ, its column shows a small frequency-response
curve (Cubase's top-mixer-row idiom) — **computed from the EQ's own parameters, never audio**, and
cached so a busy graph never pays for an unconditional per-tick repaint (`Source/UI/CLAUDE.md`). A bypassed
EQ draws dimmed; the curve sums every enabled band of the 24 and a rounded badge at its top right counts them (none for 0; tooltip "EQ: N bands. Click to open.", "EQ: 1 band." when singular); a strip with no EQ insert shows no thumbnail; **a strip with two shows the thumbnail
for only the first one in signal order**, Cubase's own single-slot idiom and a deliberate trim.

- **Curve maths** — `synth::ui::EqResponseCurve::compute` (`Source/UI/Mixer/EqResponseCurve.h`), 48
  log-spaced points over plus and minus 18 dB, built the way `EQCurveComponent::recomputeMagnitudes()`
  does: snapshot the bands and output gain once, then sample `ParametricEQModule::responseDb`. **No
  second approximation of the DSP** — that header's own comment forbids one.
- **Threading** — `synth::ui::MixerEqThumbnail` registers as a
  `juce::AudioProcessorParameter::Listener` on every one of the bound EQ's parameters.
  `parameterValueChanged` can arrive on **any** thread (a CV-modulated bell writes its resolved value
  from the audio thread), so it only calls the allocation-free, coalescing `juce::AsyncUpdater`; the
  recompute and repaint happen once, on the message thread, in `handleAsyncUpdate()` — the same
  thread-hop `HostedPluginModule::InstanceListener` uses for `audioProcessorChanged`. `paint()` reads
  only the cached magnitudes and bypass flag, never the module, so "no unconditional per-tick repaint"
  holds by construction: there is no `Timer`.
- **Undo and redo** glide the curve to the restored bands like the EQ's own curve (`EqBandGlide`,
  [undo-glide.md](../layout/undo-glide.md#points-dots-and-clips)), re-summing the cached magnitudes on each glide frame.
- **Destruction and every rebind cancel the pending update and detach every listener** before the
  module pointer can go stale, the same ordering `MixerFader::unbind()` uses.
- **Finding the EQ** — `MixerColumnComponent::setColumn()` walks `column.inserts` (already signal
  ordered) and binds the first `ParametricEQModule` it finds.
- **Show/hide (FRO352)** — the EQ row is one of the [shared sections](panel.md#shared-sections), so its
  toolbar toggle hides the curve in every column at once and the choice persists app-wide
  (`mixerSectionEqHidden`). A hidden EQ row leaves a 14 px strip reading "EQ" (or "No EQ") that
  shows it again on click, and the fader gets the 14 px difference. The thumbnail's bounds go empty
  while hidden; its `isVisible()` keeps meaning "this column has an EQ".
- **Click** — forwarded through the column's existing `onEditOnCanvas` seam with the EQ node's own
  uuid, so `MixerPanelComponent::selectOnCanvas` resolves it exactly like a column header click or the
  header's "Edit on canvas" button: macro id, then `findByMember`, else the bare node. No new
  canvas plumbing.

## Bypassing the EQ from the strip

A bypass button sits beside the curve, always visible while the strip has a curve: the insert rows' own
`MixerIconButton` with `Icon::ModuleBypass`, in the rows' rightmost column (their delete cross), the curve and its badge giving up
that width. It binds the same EQ as the curve (the first in signal order) and presses that EQ's insert row's
`toggleBypassForRow()`, so it is one undo step and the row, the canvas card and the curve always agree; an EQ inside a
folded split has no row, and the column makes the same `setBypassed` bracket itself. Pressing it opens nothing.

- **State** follows the module's bypass parameter, whatever changed it (the curve listens). Bypassed, the button is lit
  and the curve and badge are dimmed. Both ease, on a click, a key and an undo or redo, also across the column rebuild
  that follows an edit (`MixerColumnComponent.cpp`).
- **No EQ.** A strip with no EQ insert, or whose EQ curve is flat (it draws nothing), shows `MixerEmptySectionNote` in the open EQ row: "No EQ" in the collapsed strip's
  10.5 px `textDisabled` type, one screen-reader label, fading with the row like the curve.
- **Hidden** with no EQ and while the EQ section is collapsed; it fades with the section's height like the curve.
- **Keys**: a Tab stop (title "<strip> EQ bypass, on/off", accent focus ring, Return or Space), and **Shift+B**
  (`mixerToggleEqBypass`, rebindable) with the panel's keys on the strip, in column or row mode. B on the EQ row does
  the same. The tooltip names the key and follows a rebind. The Master and Direct columns have no EQ curve.
