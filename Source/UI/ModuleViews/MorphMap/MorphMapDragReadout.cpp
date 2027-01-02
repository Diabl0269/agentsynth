// MorphMapDragReadout.cpp -- the value readout of a press on the morph map: "0.42" while a slider is held or stepped,
// "X: 0.40, Y: 0.62" for the cursor and a dot. It is the shared drag readout (UI/Layout/PointerChip) placed beside the
// map, never over it, and it holds the app's hover tips off while it is up so one gesture never shows two readouts
// (docs/layout/animation.md#tooltips).
#include "MorphMap.h"
#include "MorphMapNotes.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/PointerChip/DragReadout.h"
#include "UI/Layout/PointerChip/PointerChip.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <array>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kKeyStepHoldMs = 1200; // a key step has no release, so the readout lingers this long
constexpr int kBoxGap = 8;           // between the map and the box

enum class Side { Left, Right, Above, Below };

/** How many of nine points of `box` (in `top`'s coordinates) land on another control: anything hit that is neither
    `map` nor one of the surfaces it sits on. The readout itself takes no clicks, so it never counts. */
int controlsUnder(juce::Component& top, const juce::Component& map, juce::Rectangle<int> box) {
    int hits = 0;
    for (const int x : {box.getX(), box.getCentreX(), box.getRight() - 1})
        for (const int y : {box.getY(), box.getCentreY(), box.getBottom() - 1}) {
            const auto* hit = top.getComponentAt(x, y);
            if (hit != nullptr && hit != &map && !hit->isParentOf(&map))
                ++hits;
        }
    return hits;
}

/** The first side of `map` (in `order`) with room for a box of `size` inside the window `top`, level with `level` along
    that side, over no other control; failing that, the side that covers the map least, then the fewest controls.
    `spot` is the side taken. */
PointerChipPlacement placeBesideMap(juce::Component& top, const juce::Component& mapComponent, juce::Point<int> size,
                                    juce::Point<int> level, const std::array<Side, 4>& order) {
    const auto map = top.getLocalArea(&mapComponent, mapComponent.getLocalBounds());
    const auto area = top.getLocalBounds();
    const int w = size.x, h = size.y;
    PointerChipPlacement best;
    long long bestCovered = -1;
    for (const auto side : order) {
        juce::Rectangle<int> box(level.x - w / 2, level.y - h / 2, w, h);
        if (side == Side::Left)
            box.setX(map.getX() - kBoxGap - w);
        else if (side == Side::Right)
            box.setX(map.getRight() + kBoxGap);
        else if (side == Side::Above)
            box.setY(map.getY() - kBoxGap - h);
        else
            box.setY(map.getBottom() + kBoxGap);
        const auto held = box.constrainedWithin(area);
        const auto over = held.getIntersection(map);
        // The map outweighs everything: one covered pixel of it is worse than any number of controls.
        const long long covered =
            (long long)over.getWidth() * (long long)over.getHeight() * 10 + controlsUnder(top, mapComponent, held);
        if (bestCovered < 0 || covered < bestCovered) {
            best = {held, (int)side};
            bestCovered = covered;
        }
        if (covered == 0)
            break;
    }
    return best;
}
} // namespace

juce::String MorphMap::readoutTextFor() const {
    const auto number = [](float v) { return juce::String(v, 2); }; // the XY pad's formatting
    switch (readoutFor_) {
    case ReadoutFor::StripX:
        return number(cursor_.x);
    case ReadoutFor::StripY:
        return number(cursor_.y);
    case ReadoutFor::StripZ: {
        const int target = depthTarget();
        const auto value = number(hiddenValue(target, readoutAxis_));
        if (target < 0)
            return value;
        const juce::String what =
            readoutAxis_ == 0 ? "depth " : words_.axis + " " + juce::String(readoutAxis_ + 3) + " ";
        return targetName() + ": " + what + value;
    }
    case ReadoutFor::Cursor:
        return "X: " + number(cursor_.x) + ", Y: " + number(cursor_.y);
    case ReadoutFor::Dot:
        if (readoutDot_ >= 0 && readoutDot_ < (int)dots_.size()) {
            const auto& dot = dots_[(size_t)readoutDot_];
            return "X: " + number(dot.x) + ", Y: " + number(dot.y);
        }
        return {};
    case ReadoutFor::None:
        break;
    }
    return {};
}

/** Below the map under the X slider's thumb, left of it level with the Y slider's, right of it level with a dot or the
    cursor; the opposite side, then the others, when the window has no room there. */
void MorphMap::placeReadout() {
    juce::Component* top = getTopLevelComponent();
    juce::Point<float> level;
    std::array<Side, 4> order{Side::Right, Side::Left, Side::Below, Side::Above};
    if (readoutFor_ == ReadoutFor::StripX) {
        const auto strip = getStripBounds(Axis::X);
        level = {strip.getX() + strip.getWidth() * getDrawnCursor().x, strip.getCentreY()};
        order = {Side::Below, Side::Above, Side::Right, Side::Left};
    } else if (readoutFor_ == ReadoutFor::StripY) {
        const auto strip = getStripBounds(Axis::Y);
        level = {strip.getCentreX(), strip.getY() + strip.getHeight() * getDrawnCursor().y};
        order = {Side::Left, Side::Right, Side::Below, Side::Above};
    } else if (readoutFor_ == ReadoutFor::StripZ) {
        const auto strip = getHiddenStripBounds(readoutAxis_);
        level = {strip.getCentreX(), strip.getBottom() - strip.getHeight() * getShownDepth(readoutAxis_)};
        order = {Side::Right, Side::Left, Side::Below, Side::Above};
    } else {
        level = readoutFor_ == ReadoutFor::Cursor ? getCursorCentre() : getDotCentre(readoutDot_);
    }
    const auto size = drag_readout::boxSize(synth::theme::themeOf(*this), readoutText_);
    readoutChip_->showAt(readoutText_,
                         placeBesideMap(*top, *this, size, top->getLocalPoint(this, level).roundToInt(), order));
}

juce::Rectangle<float> MorphMap::getDragReadoutBounds() const {
    const auto* chip = readoutChip_->getComponent();
    if (chip == nullptr || chip->getParentComponent() == nullptr)
        return {};
    return getLocalArea(chip->getParentComponent(), chip->getBounds()).toFloat();
}

juce::String MorphMap::getDragReadoutText() const { return readoutChip_->getText(); }
float MorphMap::getDragReadoutAlpha() const noexcept { return readoutChip_->getAlpha(); }
void MorphMap::stepReadoutForTest(double ms) { readoutChip_->stepFadeForTest(ms); }

void MorphMap::visibilityChanged() {
    if (!isVisible())
        hideReadout();
}

void MorphMap::parentHierarchyChanged() { hideReadout(); }

/** Shows what is being set (or re-texts the readout already up): the first call fades it in and takes one count of the
    app's hover-tip block, which `hideReadout` and the destructor give back. */
void MorphMap::showReadout(ReadoutFor what, int dot) {
    ++readoutHideToken_;
    readoutFor_ = what;
    readoutDot_ = dot;
    readoutText_ = readoutTextFor();
    if (readoutText_.isEmpty()) {
        hideReadout();
        return;
    }
    if (!readoutShown_) {
        readoutShown_ = true;
        readoutChip_->beginDrag();
    }
    placeReadout();
}

void MorphMap::hideReadout() {
    ++readoutHideToken_;
    if (!readoutShown_)
        return;
    readoutShown_ = false;
    readoutChip_->endDrag();
}

/** After a key step: there is no release to end it, so it fades out a moment after the last step. */
void MorphMap::holdReadoutBriefly() {
    if (!readoutShown_)
        return;
    const int token = ++readoutHideToken_;
    juce::Timer::callAfterDelay(kKeyStepHoldMs, [safe = juce::Component::SafePointer<MorphMap>(this), token] {
        if (safe != nullptr && safe->readoutHideToken_ == token)
            safe->hideReadout();
    });
}

void MorphMap::refreshReadoutText() {
    if (!readoutShown_)
        return;
    readoutText_ = readoutTextFor();
    placeReadout();
}

namespace {
/** The hidden 1x1 child that answers getState for the map's readout and stacking. */
class ReadoutStateProbe final
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit ReadoutStateProbe(const MorphMap& map)
        : map_(map) {
        setComponentID("morphMapState");
        setInterceptsMouseClicks(false, false);
        setSize(1, 1);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        into.setProperty("dragReadout", map_.getDragReadoutText());
        into.setProperty("dragReadoutAlpha", map_.getDragReadoutAlpha());
        const auto box = map_.getDragReadoutBounds();
        into.setProperty("dragReadoutOverMap", box.intersects(map_.getLocalBounds().toFloat()));
        const auto order = map_.getStackOrder();
        into.setProperty("topDot", order.empty() ? -1 : order.back());
        juce::Array<juce::var> notes;
        for (const auto& n : map_.getNotes().drawn())
            if (!n.leaving)
                notes.add(n.name + "@" + juce::String(n.shape));
        into.setProperty("noteDots", notes.size());
        into.setProperty("notes", notes);
    }

private:
    const MorphMap& map_;
};
} // namespace

void MorphMap::addReadoutStateProbe() {
    readoutChip_ = std::make_unique<PointerChip>(*this, "morphReadoutChip");
    readoutStateProbe_ = std::make_unique<ReadoutStateProbe>(*this);
    addChildComponent(*readoutStateProbe_);
    readoutStateProbe_->setVisible(true);
}

} // namespace synth::ui
