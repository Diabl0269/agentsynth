// One clip as JSON for code outside the timeline document, in the document's own clip format.
#pragma once

#include "TimelineTypes.h"
#include <juce_core/juce_core.h>
#include <optional>

namespace synth {

/** Every field of the clip, notes and ids included. */
juce::var clipToVar(const Clip& clip);
/** The document loader's own checks: nullopt for anything it would refuse, such as a missing or repeated id. */
std::optional<Clip> clipFromVar(const juce::var& value);
/** Cuts the notes to what one clip may hold and gives each note without a usable id of its own a new one. */
void makeNotesStorable(Clip& clip);

} // namespace synth
