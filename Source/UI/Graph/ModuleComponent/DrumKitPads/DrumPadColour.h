#pragma once

// A Drum Kit pad's colour edits, shared by the card and the drum machine: the picker (live preview, one undo step when
// it closes) and going back to the default colour. docs/modules/drum-kit.md#a-pads-colour.

#include "UI/DrumMachine/DrumLanes.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <vector>

class AppUndoManager;
class DrumKitModule;

namespace synth::ui {

/** The kit being edited, looked up at each use; null once its module is gone. */
using DrumKitLookup = std::function<DrumKitModule*()>;

/** Gives every pad in `pads` the stored colour `argb` (0: the default) as one undo step (none when `undo` or `graph`
 *  is null, or nothing changes); how many changed. */
int setPadColoursUndoably(AppUndoManager* undo, juce::AudioProcessorGraph* graph, DrumKitModule& kit,
                          const std::vector<int>& pads, std::uint32_t argb);

/** The picker for `pads` (it opens on the first one's colour): dragging previews, closing records one undo step, and a
 *  close on the colour it opened with leaves the pads as they were. `changed` runs after every write. Null when there
 *  is no kit or no pad. */
std::unique_ptr<juce::Component> buildPadColourPicker(DrumKitLookup kit, std::vector<int> pads, AppUndoManager* undo,
                                                      juce::AudioProcessorGraph* graph,
                                                      juce::PropertiesFile* favourites, std::function<void()> changed);

/** Fills `rows`' colour edits for the drum machine's row menu. `favourites` may be null. */
void addColourEdits(KitRows& rows, DrumKitLookup kit, AppUndoManager* undo, juce::AudioProcessorGraph* graph,
                    juce::PropertiesFile* favourites);

} // namespace synth::ui
