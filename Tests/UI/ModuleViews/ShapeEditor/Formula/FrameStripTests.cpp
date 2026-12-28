// The row of a drawn wavetable's frames under a mouse: a frame lands where the drag last showed it, the row scrolls
// with a frame held at its edge, and a press on a half-hidden frame does not move the row under the pointer.
#include "../../../Layout/ViewportDragFollow.h"
#include "../../../Layout/ViewportDragFollowEvents.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FrameStrip.h"
#include <gtest/gtest.h>

using synth::ui::FrameStrip;
using viewport_drag_follow::surfaceOn;

namespace {

struct Rig {
    FrameStrip strip;
    std::vector<wavetable::FramePtr> frames;
    int selected = 0, moves = 0, movedTo = -1;
    explicit Rig(int count = 40) {
        for (int i = 0; i < count; ++i)
            frames.push_back(wavetable::DrawnFrame::fromFormula("x*" + juce::String(i + 1) + "/64"));
        strip.setSize(420, FrameStrip::kHeight);
        strip.onSelect = [this](int frame) { strip.setFrames(frames, selected = frame); };
        strip.onMove = [this](int from, int to) {
            ++moves;
            movedTo = to;
            const auto moved = frames[(size_t)from];
            frames.erase(frames.begin() + from);
            frames.insert(frames.begin() + to, moved);
            strip.setFrames(frames, selected = to);
        };
        strip.setFrames(frames, 0);
    }
};

viewport_drag_follow::DragTarget targetOn(std::shared_ptr<Rig> rig, int pressed) {
    viewport_drag_follow::DragTarget t;
    auto& strip = rig->strip;
    t.keepAlive = rig;
    t.viewport = &strip.getViewForTest();
    t.horizontal = true;
    t.target = [&strip] { return strip.getViewForTest().getViewedComponent(); };
    t.cross = 20.0f;
    t.pressAt = (float)strip.getFrameBounds(pressed).getCentreX();
    t.draggedPosition = [&strip, pressed] { return (float)strip.getFrameBounds(pressed).getX(); };
    t.commits = [r = rig.get()] { return r->moves; };
    t.escape = [&strip] { return strip.getDragForTest().sendEscapeForTest(); };
    t.frame = [&strip] { strip.getDragForTest().edgeFollowFrameForTest(); };
    return t;
}

} // namespace

TEST(FrameStripDrag, AFrameHeldAtTheEdgeScrollsTheRowAndStaysUnderThePointer) {
    viewport_drag_follow::expectFollows([] { return surfaceOn(targetOn(std::make_shared<Rig>(), 2)); });
}

TEST(FrameStripDrag, AFrameLandsWhereTheDragLastShowedIt) {
    for (const float to : {30.0f, 95.0f, 230.0f, 330.0f}) {
        auto rig = std::make_shared<Rig>(6);
        const auto dragged = rig->frames[2];
        auto s = surfaceOn(targetOn(rig, 2));
        s.press(s.pressAt);
        s.dragEvent(s.pressAt + 12.0f);
        s.dragEvent(to);
        const int shown = rig->strip.getDragForTest().animator().getInsertionIndex();
        s.release(to);
        EXPECT_EQ(rig->frames[(size_t)shown], dragged) << to;
        EXPECT_EQ(rig->selected, shown) << to;
    }
}

TEST(FrameStripDrag, APressOnAHalfHiddenFrameLeavesTheRowUnderThePointer) {
    auto rig = std::make_shared<Rig>();
    auto& view = rig->strip.getViewForTest();
    view.setViewPosition(30, 0);
    auto s = surfaceOn(targetOn(rig, 0));
    s.press(10.0f);
    EXPECT_EQ(rig->selected, 0);
    EXPECT_EQ(view.getViewPositionX(), 30);
    s.release(10.0f);
    EXPECT_EQ(rig->moves, 0);
}
