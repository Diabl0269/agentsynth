#pragma once

// MacroFaceGeometry.h: where a folded macro's face puts its jacks and how wide and tall the card is. Pure, so the port
// layout (MacroGroupController::macroCardPortLayout), the card and the sync pass read one set of numbers. The jack
// rows are ModuleComponent's own (a 38 px header, a row every 20 px, the body below the lowest jack by
// kPortLabelClearance), so a faced macro's jacks read like any module card's. docs/layout/macro-cards.md.

#include "MacroFace.h"
#include "MacroSet.h"
#include "Modules/CardWidthSteps.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Layout/LayoutUtil.h"
#include <algorithm>

namespace macro_face {

inline constexpr int kHeaderY = 38;         // ModuleComponent::kPortGutterHeaderHeight
inline constexpr int kRowStep = 20;         // one jack row
inline constexpr int kBandInset = 4;        // the body panel's inset from the card edge
inline constexpr float kPanelRadius = 6.0f; // the body panel's corner radius
inline constexpr int kMinHeight = 90;       // never shorter than a plain folded card

/** True when `macro` draws its face: folded and carrying one (or previewing one). */
inline bool drawsFace(const synth::Macro& macro) { return macro.collapsed && macro.shownFace() != nullptr; }

/** The card width: the face's step, never narrower than a standard card. */
inline int cardWidth(const synth::MacroFace& face) {
    return synth::cardwidth::widthFor(synth::LayoutUtil::kSingleWidth, std::optional<double>(face.widthStep));
}

/** A jack's centre y in card pixels for row `row` (0 = the first). */
inline int jackY(int row) { return kHeaderY + row * kRowStep + kRowStep; }

/** The y the body starts at: below the lowest of `rowsOnBusiestSide` jack rows (getContentTopY's rule). */
inline int bodyTop(int rowsOnBusiestSide) {
    int y = kHeaderY;
    if (rowsOnBusiestSide > 0)
        y = std::max(y, jackY(rowsOnBusiestSide - 1) + synth::cardbody::kPortLabelClearance);
    return y;
}

} // namespace macro_face
