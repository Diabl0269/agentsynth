// PointEditorMatrixZoomProbes.cpp -- the matrix column for zooming a point editor in: Cmd+wheel and a pinch keep the
// place under the pointer, a sideways swipe pans, the keys fit, a plain wheel zooms nothing, and none of it is an edit.
#include "PointEditorMatrixProbes.h"
#include "UI/Layout/EdgeScrollPump.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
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

} // namespace

std::string PointDriver::dragToEdge() {
    auto* zoom = zoomView();
    if (zoom == nullptr)
        return "the view cannot scroll";
    const int p = movePoint();
    pinch(dot(p), 4.0f);
    const auto from = dot(p);
    const juce::Point<float> edge((float)surface().getWidth() - 2.0f, from.y);
    press(from);
    for (int i = 1; i <= 10; ++i)
        dragTo(from + (edge - from) * ((float)i / 10.0f), kAlt);
    const double before = zoom->view().start;
    for (int i = 0; i < 10; ++i)
        zoom->edgeScrollForTest().frameForTest();
    const double after = zoom->view().start;
    int held = 0;
    const float heldX = heldDot(p).x;
    for (int i = 0; i < points(); ++i)
        held += selectedDot(i) && std::abs(heldDot(i).x - edge.x) < 20.0f ? 1 : 0;
    release(edge, kAlt);
    if (!(after > before))
        return "the zoomed view did not scroll";
    if (held != 1)
        return said("the dot did not stay with the pointer at ", edge.x, " while the view scrolled: it is at ", heldX);
    return zoom->edgeScrollForTest().isRunning() ? "the scroll went on after the release" : "";
}

bool zoomOntoThePoints(PointDriver& d) {
    auto* zoom = d.zoomView();
    if (zoom == nullptr)
        return false;
    const auto width = (double)d.surface().getWidth();
    double left = 1.0, right = 0.0;
    for (int i = 0; i < d.points(); ++i) {
        left = std::min(left, (double)d.dot(i).x / width - 0.06);
        right = std::max(right, (double)d.dot(i).x / width + 0.06);
    }
    zoom->setView({left, right - left});
    return !zoom->view().isFit();
}

std::string zoomKeepsThePointerPlace(PointDriver& d) {
    auto* zoom = d.zoomView();
    if (zoom == nullptr)
        return "it cannot zoom";
    const int p = d.movePoint();
    int steps = d.editSteps();
    const double position = d.position(p), value = d.value(p);
    const auto at = d.dot(p);
    const float gap = d.dot(p + 1).x - at.x;

    d.wheel(at, 0.0f, 0.25f, kCmd);
    const double notch = zoom->view().zoom();
    if (notch < 1.05 || notch > 1.2)
        return said("one Cmd+wheel notch zoomed by ", notch);
    for (int i = 0; i < 20; ++i)
        d.wheel(at, 0.0f, 0.25f, kCmd);
    if (std::abs(d.dot(p).x - at.x) > 1.0f)
        return said("the dot under the pointer went from ", at.x, " to ", d.dot(p).x, " while the wheel zoomed");
    if (std::abs((d.dot(p + 1).x - d.dot(p).x) / gap - (float)zoom->view().zoom()) > 0.05f)
        return "the gap to the next dot did not grow with the zoom";
    const double wheeled = zoom->view().zoom();
    d.pinch(at, 1.5f);
    if (std::abs(zoom->view().zoom() / wheeled - 1.5) > 0.01 || std::abs(d.dot(p).x - at.x) > 1.0f)
        return said("a pinch by 1.5 went from ", wheeled, "x to ", zoom->view().zoom(), "x, the dot to ", d.dot(p).x);

    const auto before = zoom->view();
    const int beforePlain = d.editSteps();
    d.wheel(at, 0.0f, 0.25f, 0); // may be an edit of its own (the EQ's Q), never a zoom
    steps += d.editSteps() - beforePlain;
    if (!(zoom->view() == before))
        return "a plain vertical wheel moved the view";
    d.wheel(at, -0.25f, 0.0f, 0);
    const double swiped = zoom->view().start;
    if (swiped == before.start || zoom->view().span != before.span)
        return "a sideways swipe did not pan";
    d.wheel(at, 0.0f, 0.25f, kShift);
    if (std::abs(zoom->view().start - before.start) > 1.0e-6)
        return "Shift+wheel did not pan back";

    for (int i = 0; i < 200; ++i)
        d.wheel(at, 0.0f, 0.25f, kCmd);
    if (std::abs(zoom->view().zoom() - synth::ui::PointViewZoom::kMaxZoom) > 1.0e-6)
        return said("the deepest zoom is ", zoom->view().zoom());
    for (int i = 0; i < 400; ++i)
        d.wheel(at, 0.0f, -0.25f, kCmd);
    if (!zoom->view().isFit() || std::abs(d.dot(p).x - at.x) > 0.01f)
        return "zooming all the way out did not end at the whole curve";
    if (d.editSteps() != steps || d.position(p) != position || d.value(p) != value)
        return said("zooming made ", d.editSteps() - steps, " undo steps");

    // The dot the keys pick is brought into view.
    if (d.ordered()) {
        d.selectPoint(0);
        d.pinch(d.dot(0), 8.0f);
        if (!d.key(juce::KeyPress::rightKey, 0))
            return "";
        const float x = d.dot(d.selectedIndex()).x;
        if (x < 0.0f || x > (float)d.surface().getWidth())
            return said("the dot the keys picked is out of view at ", x);
    }
    return "";
}

} // namespace point_matrix
