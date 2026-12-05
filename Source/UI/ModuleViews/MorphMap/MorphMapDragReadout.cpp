// MorphMapDragReadout.cpp -- the value readout of a press on the morph map: "Morph X 0.42" while a slider is held or
// stepped, "Morph X 0.40, Morph Y 0.62" for the cursor and "<shape> X 0.30, Y 0.25" for a dot. It is the shared drag
// readout (UI/Layout/PointerChip/DragReadout.h) painted on the map, and it holds the app's hover
// tips off while it is up so one gesture never shows two readouts (docs/layout/animation.md#tooltips).
#include "MorphMap.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/PointerChip/DragReadout.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kKeyStepHoldMs = 1200; // a key step has no release, so the readout lingers this long
constexpr float kBoxGap = 8.0f;
} // namespace

juce::String MorphMap::readoutTextFor() const {
    const auto number = [](float v) { return juce::String(v, 2); }; // the XY pad's formatting
    switch (readoutFor_) {
    case ReadoutFor::StripX:
        return "Morph X " + number(cursor_.x);
    case ReadoutFor::StripY:
        return "Morph Y " + number(cursor_.y);
    case ReadoutFor::Cursor:
        return "Morph X " + number(cursor_.x) + ", Morph Y " + number(cursor_.y);
    case ReadoutFor::Dot:
        if (readoutDot_ >= 0 && readoutDot_ < (int)dots_.size()) {
            const auto& dot = dots_[(size_t)readoutDot_];
            const auto name = dot.name.isEmpty() ? "Shape " + juce::String(readoutDot_ + 1) : dot.name;
            return name + " X " + number(dot.x) + ", Y " + number(dot.y);
        }
        return {};
    case ReadoutFor::None:
        break;
    }
    return {};
}

/** Beside what is being moved, inside the map: above the slider's thumb for X, right of it for Y, above a dot or the
    cursor (below it when there is no room above). */
juce::Rectangle<float> MorphMap::readoutBox() const {
    const auto& theme = synth::theme::themeOf(*this);
    const auto size = drag_readout::boxSize(theme, readoutText_);
    const float w = (float)size.x;
    const float h = (float)size.y;
    const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
    juce::Rectangle<float> box(w, h);
    switch (readoutFor_) {
    case ReadoutFor::StripX: {
        const auto strip = getStripBounds(Axis::X);
        box.setCentre(strip.getX() + strip.getWidth() * getDrawnCursor().x, strip.getY() - kBoxGap - h * 0.5f);
        break;
    }
    case ReadoutFor::StripY: {
        const auto strip = getStripBounds(Axis::Y);
        box.setPosition(strip.getRight() + kBoxGap, strip.getY() + strip.getHeight() * getDrawnCursor().y - h * 0.5f);
        break;
    }
    default: {
        const auto at = readoutFor_ == ReadoutFor::Cursor ? getCursorCentre() : getDotCentre(readoutDot_);
        const float above = at.y - kDotRadius - kBoxGap - h;
        box.setPosition(at.x - w * 0.5f, above >= bounds.getY() ? above : at.y + kDotRadius + kBoxGap);
        break;
    }
    }
    return box.constrainedWithin(bounds);
}

void MorphMap::paintDragReadout(juce::Graphics& g) const {
    const float alpha = readoutFade_.alpha();
    if (alpha <= 0.0f || readoutText_.isEmpty())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const auto box = readoutBox();
    drag_readout::paint(g, theme, box, readoutText_, alpha);
}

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
        AppTooltipWindow::blockHoverTips(true);
        drag_readout::fadeTo(readoutFade_, true);
    }
    repaint();
}

void MorphMap::hideReadout() {
    ++readoutHideToken_;
    if (!readoutShown_)
        return;
    readoutShown_ = false;
    AppTooltipWindow::blockHoverTips(false);
    drag_readout::fadeTo(readoutFade_, false);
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
    repaint();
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
        const auto order = map_.getStackOrder();
        into.setProperty("topDot", order.empty() ? -1 : order.back());
    }

private:
    const MorphMap& map_;
};
} // namespace

void MorphMap::addReadoutStateProbe() {
    readoutStateProbe_ = std::make_unique<ReadoutStateProbe>(*this);
    addChildComponent(*readoutStateProbe_);
    readoutStateProbe_->setVisible(true);
}

} // namespace synth::ui
