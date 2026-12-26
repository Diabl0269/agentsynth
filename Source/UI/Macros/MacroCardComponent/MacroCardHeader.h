#pragma once

// MacroCardHeader.h: where a macro's header puts its fold arrow, folded (the card) and open (the border on the canvas),
// so the arrow is one chip in one corner in both states and rides the fold between them. docs/layout/macro-cards.md.

#include "MacroFaceGeometry.h"
#include "MacroSet.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"

namespace macro_card {

inline constexpr int kFoldSlot = 0;               // the fold arrow, at the right end
inline constexpr int kEditSlot = 1;               // Edit, beside it on a card with a face
inline constexpr int kPlainHeaderCentreY = 16;    // the header line of a macro with no face
inline constexpr float kPlainTitleHeight = 13.0f; // the name of a macro with no face
inline constexpr int kIconSide = 14;              // the picture before the name
inline constexpr int kIconGap = 5;                // between the two

/** The header line of `macro`'s card, and of its border while it is open. */
inline int headerCentreY(const synth::Macro& macro) {
    return macro.shownFace() != nullptr ? macro_face::titleStripFor(macro.shownFace()->header.title) / 2
                                        : kPlainHeaderCentreY;
}

/** The fold arrow's chip on a card or border drawn at `frame`, its header line `centreY` under the top. */
inline juce::Rectangle<float> foldChipIn(juce::Rectangle<float> frame, int centreY) {
    const auto chip = synth::ui::cardChipIn(synth::ui::cardHeaderChipBounds(0, kFoldSlot, centreY));
    return chip.translated(frame.getRight(), frame.getY());
}

/** A folded module's icon in `ink`, filling `area`; nothing for None. */
void paintTitleIcon(juce::Graphics& g, synth::MacroFaceHeader::Icon icon, juce::Rectangle<float> area,
                    juce::Colour ink);

} // namespace macro_card
