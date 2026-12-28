// PointEditorMatrixPressAddProbes.cpp -- the matrix columns for the add on the second press of a double-click: the
// point is there before the release, a wobble leaves it where it is, a drag takes it along, and it is one undo step.
#include "PointEditorMatrixProbes.h"
#include <cmath>
#include <sstream>

namespace point_matrix {
namespace {

template <typename... Parts>
std::string said(const Parts&... parts) {
    std::ostringstream out;
    (out << ... << parts);
    return out.str();
}

/** The first click and the second press, with the button left down. "" when that press added the point. */
std::string pressTwice(PointDriver& d, juce::Point<float> spot) {
    const int n = d.points();
    d.click(spot);
    if (d.points() != n)
        return "a single click on empty space added a point";
    d.press(spot, 0, 2);
    if (d.points() != n + 1)
        return said("the second press left ", d.points(), " points before its release, expected ", n + 1);
    if (d.selected() != 1 || d.selectedIndex() < 0)
        return said("the point the press added is not the one selected (", d.selected(), " selected)");
    return "";
}

} // namespace

std::string doubleClickAdd(PointDriver& d) {
    const int n = d.points(), steps = d.editSteps();
    const auto spot = d.emptySpot();
    if (auto problem = pressTwice(d, spot); !problem.empty())
        return problem;
    // A hand that holds still wobbles, and after a while JUCE calls that a drag: the point stays where it was put.
    const int added = d.selectedIndex();
    const double position = d.heldPosition(added), value = d.heldValue(added);
    const auto wobble = spot + juce::Point<float>(2.0f, 1.0f);
    d.dragTo(wobble);
    if (d.heldPosition(added) != position || d.heldValue(added) != value)
        return "a 2 px wobble moved the point the press added";
    d.release(wobble, 0, 2, false);
    d.surface().mouseDoubleClick(d.clickEvent(wobble, 2));
    if (d.points() != n + 1)
        return said("a double-click on empty space left ", d.points(), " points, expected ", n + 1);
    if (d.editSteps() != steps + 1)
        return said("an add was ", d.editSteps() - steps, " undo steps");
    // The third click of a triple click, which brings mouseDoubleClick once more.
    d.press(spot, 0, 3);
    d.release(spot, 0, 3, false);
    d.surface().mouseDoubleClick(d.clickEvent(spot, 3));
    if (d.points() != n + 1 || d.editSteps() != steps + 1)
        return said("a third click left ", d.points(), " points after ", d.editSteps() - steps, " undo steps");
    return "";
}

// A drag ends the double-click for JUCE: the release carries a click count of 1 and no mouseDoubleClick follows.
std::string doubleClickAddThenDrag(PointDriver& d) {
    d.selectPoint(1);
    if (!d.moveKey(juce::KeyPress::upKey)) // one committed edit, so an undo has a saved state to go back to
        return "the baseline nudge was not taken";
    const int n = d.points(), steps = d.editSteps();
    const auto spot = d.emptySpot();
    if (auto problem = pressTwice(d, spot); !problem.empty())
        return problem;
    const auto& surface = d.surface();
    const float dx = spot.x + 24.0f > (float)surface.getWidth() * 0.85f ? -24.0f : 24.0f;
    const float dy = spot.y + 30.0f > (float)surface.getHeight() * 0.85f ? -30.0f : 30.0f;
    const double position = d.heldPosition(d.selectedIndex()), value = d.heldValue(d.selectedIndex());
    for (int i = 1; i <= 10; ++i)
        d.dragTo(spot + juce::Point<float>(dx, dy) * ((float)i / 10.0f));
    const double heldPosition = d.heldPosition(d.selectedIndex()), heldValue = d.heldValue(d.selectedIndex());
    if (dx > 0.0f ? heldPosition <= position : heldPosition >= position)
        return said("the held point did not follow the pointer sideways (", position, " -> ", heldPosition, ")");
    if (dy > 0.0f ? heldValue >= value : heldValue <= value)
        return said("the held point did not follow the pointer up or down (", value, " -> ", heldValue, ")");
    d.release(spot + juce::Point<float>(dx, dy));
    if (d.points() != n + 1 || d.selected() != 1 || d.selectedIndex() < 0)
        return said("the release left ", d.points(), " points and ", d.selected(), " selected");
    if (std::abs(d.position(d.selectedIndex()) - heldPosition) > 1e-6 ||
        std::abs(d.value(d.selectedIndex()) - heldValue) > 1e-6)
        return "the release did not leave the point where it was dragged";
    if (d.editSteps() != steps + 1)
        return said("an add with its drag was ", d.editSteps() - steps, " undo steps");
    if (d.undo() && d.points() != n)
        return said("one undo left ", d.points(), " points, expected ", n);
    return "";
}

} // namespace point_matrix
