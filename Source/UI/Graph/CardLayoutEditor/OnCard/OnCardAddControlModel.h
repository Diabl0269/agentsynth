#pragma once

// What the on-card editor's "+ Add control" panel lists and how adding one changes the layout: read from
// the card's plan and written back as a pure layout change, with no UI.
// docs/layout/module-card-layout.md#editing-a-layout.

#include "Modules/CardLayout.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth {
class CardBody;
}

namespace synth::ui {

/** A control the card does not show now: one the layout hid (the More row keeps its settings) or never placed. */
struct AddableControl {
    juce::String paramId;
    juce::String name; ///< What the card would call it (the label override, else the parameter's name).
    /** A face's list only: the module the control belongs to. Rows are listed under it, and it is spoken with them. */
    juce::String group;
    bool enabled = true; ///< False for a row that only says why nothing can be added.
    /** Listed whatever the query is, after the matches (the face's "New knob of your own"). */
    bool alwaysListed = false;
};

/** Every control in `body`'s More row, in declaration order. */
std::vector<AddableControl> addableControls(const synth::CardBody& body);

/** The controls matching `query` (the app's one matcher): best match first, or in their own order when they are
 *  grouped (a group's name matches too); all of them for a blank query. `alwaysListed` rows come last. */
std::vector<AddableControl> matchingControls(const std::vector<AddableControl>& controls, const juce::String& query);

/** "3 hidden controls", "1 hidden control", or with a query "2 of 3 hidden controls" / "No control matches";
 *  `noun` replaces "hidden control". */
juce::String addCountText(int shown, int total, const juce::String& query, const juce::String& noun = "hidden control");

/** Index of the last grid section of `layout` that is not the footer or the mode row, or -1. */
int lastGridSectionIndex(const CardLayout& layout);

/** The index in the card's plan of `layout`'s section `index`: the plan lists the footer last. */
int planSectionIndexOf(const CardLayout& layout, int index);

/** The index in `layout` of the section the card's plan lists at `planIndex`, or -1. */
int layoutSectionIndexOfPlan(const CardLayout& layout, int planIndex);

/** `layout` with `paramId` shown in section `section` (-1 = the section it belongs to: the one that lists it,
 *  else the one `codeDefault` (may be null) puts it in, else the last grid group; one is made first when the
 *  layout has none), taking `at` as its free position when given. An item it already had keeps its widget,
 *  label and range and leaves `hidden`; it keeps its place in `section` when it was listed there, else it
 *  goes to the end of `section` and leaves its old one. */
CardLayout withControlAdded(CardLayout layout, const juce::String& paramId, std::optional<juce::Point<int>> at,
                            int section = -1, const CardLayout* codeDefault = nullptr);

} // namespace synth::ui
