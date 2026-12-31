// EqScanText.h -- the words of a whole-song scan (docs/layout/visualizers.md#scanning-the-whole-song).
#pragma once

#include "EqClashScan.h"

namespace synth::ui {

/** "Scan song", "Scan again", or "42%" while it runs. */
juce::String scanButtonText(EqClashScan::State state, int percent);
/** "3 places in the song" */
juce::String scanPlacesText(int places);
/** "3 places in the song where Kick clashes with Bass" */
juce::String scanCountText(const juce::String& track, const juce::String& edited, int places);
/** "3 tracks clash with Bass", "Nothing clashes with Bass" */
juce::String scanResultText(const juce::String& edited, int tracks);
/** "Bars 17-24" with an en dash, "Bar 17" for one. */
juce::String scanBarsText(const synth::ClashPlace& place);
/** "loudest at 2.1 kHz" */
juce::String scanLoudestText(const synth::ClashPlace& place);
/** "Jump to bars 17-24" with an en dash. */
juce::String scanJumpText(const synth::ClashPlace& place);

} // namespace synth::ui
