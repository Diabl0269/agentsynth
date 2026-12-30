#pragma once

#include "SelectionContext.h"
#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::chipgroups {

/** Where a part above the request field came from. */
enum class Source { point, pin, live };

/** One chip: the parts (indices into the shown list) it stands for. A point and a live part are one each; the pins of
 *  one kind are one chip together. */
struct Group {
    Source source = Source::pin;
    selectionctx::Kind kind = selectionctx::Kind::cards;
    std::vector<size_t> members;
};

/** One row of the list a group or "+n" opens. */
struct Item {
    juce::String key; ///< which thing the row is
    selectionctx::Kind kind = selectionctx::Kind::cards;
    juce::String name;
};

/** The chips of the shown parts, in the order they are drawn: a chip per kind of pin (in Kind order), then the points,
 *  then the live selection. */
std::vector<Group> group(const std::vector<selectionctx::Part>& parts, const std::vector<Source>& from);

/** The kind a part is grouped under: a control asked about and the control touched last are one. */
selectionctx::Kind groupKind(selectionctx::Kind kind);

/** The things one part names: its items, else itself. */
std::vector<selectionctx::Part> itemsOf(const selectionctx::Part& part);

/** The name alone, without a type prefix, as a list row shows it. */
juce::String itemName(const selectionctx::Part& part);

/** "2 cards": how many of a kind. */
juce::String countText(selectionctx::Kind kind, int count);

/** A list heading ("Cards"). */
juce::String heading(selectionctx::Kind kind);

/** The kind's glyph in its kind's theme colour, inside `box`. */
void paintMark(juce::Graphics& g, selectionctx::Kind kind, juce::Rectangle<float> box,
               const synth::theme::Colors& colours);

} // namespace synth::chipgroups
