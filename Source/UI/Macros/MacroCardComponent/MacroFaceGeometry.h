#pragma once

// MacroFaceGeometry.h: where a folded macro's face puts its jacks and how wide and tall the card is. Pure, so the port
// layout (MacroGroupController::macroCardPortLayout), the card and the sync pass read one set of numbers. The jack
// rows step like a module card's (every 20 px, the body below the lowest jack by kPortLabelClearance) and start right
// under the title strip, on the panel that holds the controls. docs/layout/macro-cards.md.

#include "MacroFace.h"
#include "MacroSet.h"
#include "Modules/CardWidthSteps.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Layout/LayoutUtil.h"
#include <algorithm>

namespace macro_face {

inline constexpr int kTitleStrip = 32;      // the title strip: the name and the buttons on the macro's colour
inline constexpr int kSmallTitleStrip = 28; // the same around a small name
inline constexpr int kLargeTitleStrip = 42; // and around a large one
inline constexpr int kFirstJack = 14;       // the first jack's centre under the strip
inline constexpr int kNoJackPad = 8;        // the body's top under the strip on a card with no jack
inline constexpr int kRowStep = 20;         // one jack row
inline constexpr int kBandInset = 4;        // the body panel's inset from the card edge
inline constexpr float kPanelRadius = 6.0f; // the body panel's corner radius
inline constexpr int kMinHeight = 90;       // never shorter than a plain folded card
inline constexpr int kBetweenPad = 6;       // above and under what stands between the port names
inline constexpr int kWaveHeight = 44;      // the live wave there
inline constexpr int kPortNameRoom = 72;    // each side's jack and name while something stands between them

/** True when `macro` draws its face: folded and carrying one (or previewing one). */
inline bool drawsFace(const synth::Macro& macro) { return macro.collapsed && macro.shownFace() != nullptr; }

/** The card width: the face's step, never narrower than a standard card. */
inline int cardWidth(const synth::MacroFace& face) {
    return synth::cardwidth::widthFor(synth::LayoutUtil::kSingleWidth, std::optional<double>(face.widthStep));
}

/** The title strip's height for a name of this size: the only thing that changes it. */
inline int titleStripFor(synth::MacroFaceHeader::Title title) {
    using Title = synth::MacroFaceHeader::Title;
    return title == Title::Small ? kSmallTitleStrip : title == Title::Large ? kLargeTitleStrip : kTitleStrip;
}

/** The name's font height in a strip this tall: 11.5, 13 or 17, and in between while the strip changes size. */
inline float titleFontHeight(int strip) {
    if (strip <= kTitleStrip)
        return juce::jmap((float)std::max(strip, kSmallTitleStrip), (float)kSmallTitleStrip, (float)kTitleStrip, 11.5f,
                          13.0f);
    return juce::jmap((float)std::min(strip, kLargeTitleStrip), (float)kTitleStrip, (float)kLargeTitleStrip, 13.0f,
                      17.0f);
}

/** How many of the macro's own knobs fit between the port names at `widthStep`. */
inline int knobsBetween(double widthStep) { return widthStep < 1.5 ? 2 : 4; }

/** The knobs `face` asks for there (0 unless its header does). */
inline int bandKnobsOf(const synth::MacroFace& face) {
    return face.header.between == synth::MacroFaceHeader::Between::Knobs ? knobsBetween(face.widthStep) : 0;
}

/** The port whose sound the live wave draws: the first audio output; null without one. */
inline const synth::MacroPort* firstAudioOutput(const synth::Macro& macro) {
    const synth::MacroPort* first = nullptr;
    for (const auto& port : macro.ports)
        if (!port.isInput && port.kind == synth::MacroPortKind::AudioCV &&
            (first == nullptr || port.order < first->order))
            first = &port;
    return first;
}

/** Why "My knobs" or "Live wave" cannot stand between the port names: the header panel's and the assistant's words. */
inline constexpr const char* kNoKnobReason = "My knobs: add a knob of your own first";
inline constexpr const char* kNoWaveReason = "Live wave: needs an audio output";

/** True when `face` carries a knob of a Macros card, which is what "My knobs" shows. */
inline bool hasOwnKnob(const synth::MacroFace& face) {
    for (const auto& section : face.layout.sections)
        for (const auto& item : section.items)
            if (const auto* param = std::get_if<synth::CardParamItem>(&item);
                param != nullptr && synth::macroIndexOf(param->paramId) >= 0)
                return true;
    return false;
}

/** A jack's centre y in card pixels for row `row` (0 = the first). */
inline int jackY(int row, int strip = kTitleStrip) { return strip + kFirstJack + row * kRowStep; }

/** The y the body starts at: below the lowest of `rowsOnBusiestSide` jack rows (getContentTopY's rule). */
inline int bodyTop(int rowsOnBusiestSide, int strip = kTitleStrip) {
    return rowsOnBusiestSide > 0 ? jackY(rowsOnBusiestSide - 1, strip) + synth::cardbody::kPortLabelClearance
                                 : strip + kNoJackPad;
}

/** The same with something `betweenHeight` tall between the port names (0 = nothing there). */
inline int bodyTop(int rowsOnBusiestSide, int strip, int betweenHeight) {
    const int under = betweenHeight > 0 ? strip + 2 * kBetweenPad + betweenHeight : 0;
    return std::max(bodyTop(rowsOnBusiestSide, strip), under);
}

/** Where that stands on a card `width` wide: between the port names, centred in the room above the body. */
inline juce::Rectangle<int> betweenArea(int width, int strip, int rowsOnBusiestSide, int betweenHeight) {
    const int room = bodyTop(rowsOnBusiestSide, strip, betweenHeight) - strip;
    return {kPortNameRoom, strip + (room - betweenHeight) / 2, width - 2 * kPortNameRoom, betweenHeight};
}

} // namespace macro_face
