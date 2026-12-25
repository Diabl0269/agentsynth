#pragma once

#include <array>
#include <optional>

namespace synth::cardwidth {

/** The widths a module card may take, in card columns of `kColumnPx` each: 1, 1.5, 2 and 2.5. A card's layout stores
 *  one of these (`CardLayout::widthStep`); absent means the width the card's content gives it today. Plain data: no
 *  UI or plugin knowledge, so a built-in card and a macro face share it. docs/layout/card-width-steps.md. */
inline constexpr int kColumnPx = 280;
inline constexpr std::array<double, 4> kSteps{1.0, 1.5, 2.0, 2.5};

/** True when `step` is one of `kSteps`. */
bool isStep(double step) noexcept;

/** The card's width in px at `step` (280, 420, 560 or 700). */
int stepWidthPx(double step) noexcept;

/** The narrowest step that is at least `widthPx` wide; the widest step when `widthPx` is beyond it. */
double smallestStepFitting(int widthPx) noexcept;

/** The step nearest `widthPx`, never narrower than `smallestStepFitting(minWidthPx)`. */
double snapToStep(int widthPx, int minWidthPx) noexcept;

/** The step `direction` (+1 wider, -1 narrower) from `current`, kept within [smallestStepFitting(minWidthPx), widest];
 *  `current` itself when it cannot move that way. */
double stepBy(double current, int direction, int minWidthPx) noexcept;

/** The width a card draws: its stored step's width, but never less than `contentWidthPx`, which its content needs
 *  (an absent step draws exactly `contentWidthPx`). */
int widthFor(int contentWidthPx, const std::optional<double>& step) noexcept;

/** The step a layout stores after an edit moved the content's need from `needBeforePx` to `needAfterPx`; `stored` is
 *  the step it had. An edit that leaves the need alone keeps `stored` as it was, so a width the person chose survives
 *  it. A need that grows keeps `stored` when it already fits and otherwise takes the smallest step that fits; a need
 *  that shrinks takes the smallest step that fits, except that a layout with no step stays without one (its width
 *  already follows its content). */
std::optional<double> stepAfterEdit(const std::optional<double>& stored, int needBeforePx, int needAfterPx) noexcept;

} // namespace synth::cardwidth
