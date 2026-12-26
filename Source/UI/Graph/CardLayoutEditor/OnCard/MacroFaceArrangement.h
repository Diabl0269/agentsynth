#pragma once

// MacroFaceArrangement.h -- the two ways a macro's face can be grouped by module: side by side as columns, or one row
// a module. docs/macros/custom-module-design.md.

#include "MacroFaceSuggestion.h"
#include "OnCardLayoutSource.h"

namespace synth::ui {

/** The face's own controls grouped by module in the members' order, the macro's own knobs first and untitled, each
 * group titled with its module's name unless the macro has one module only. It places what `layout` holds and nothing
 * else; the names, widgets, conditions and group titles the user gave stay. */
CardLayout arrangedFaceLayout(const CardLayout& layout, const std::vector<FaceMember>& members,
                              FaceArrangement arrangement);

/** The arrangement `layout` stands in, or none after a hand arrangement (and for a face made before there was one). */
std::optional<FaceArrangement> arrangementOf(const CardLayout& layout, const std::vector<FaceMember>& members);

/** The macro's members that are not Macros modules. */
int moduleCountOf(const std::vector<FaceMember>& members);

/** The items that put `controls[index]` on a face: itself, the controls it trades places with and their Sync button. */
std::vector<CardItem> faceItemsFor(const FaceMember& member, size_t index);

/** `items` (faceItemsFor) added to a face: at their place in an arranged one, else in their module's group, else where
 *  that face takes new controls. */
CardLayout withAddedToFace(const CardLayout& layout, const std::vector<FaceMember>& members, const FaceMember& owner,
                           std::vector<CardItem> items);

/** Under its module's title a caption need not say the module again: "Type", not "Filter Type", under "Filter". */
void dropTitleFromCaptions(CardSection& section, const std::vector<FaceMember>& members);

/** The narrowest card on which `layout`'s module groups stand side by side: 1, 1.5 or 2 card widths. */
double openingWidthStep(const CardLayout& layout);

} // namespace synth::ui
