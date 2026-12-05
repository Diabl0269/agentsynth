// Concern: the chip's component -- where it is parented, how it fades and how a flip glides (see PointerChip.h).
#include "PointerChip.h"

#include "DragReadout.h"
#include "PointerChipPlacement.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/KeyGlide/KeyedPointTween.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/ToolCursors.h"

namespace synth::ui {

namespace {
constexpr KeyedPointTween::Key kGlideKey = 0;

/** The screen picture of the pointer over `surface`: its tool cursor's image, else about an arrow's size. */
juce::Rectangle<int> cursorBounds(juce::Component& surface, juce::Point<int> pointer) {
    if (const auto* custom = findToolCursorImage(surface.getMouseCursor()))
        return custom->image.getBounds().withPosition(pointer - custom->hotspot);
    return {pointer.x, pointer.y, 12, 20};
}
} // namespace

class PointerChip::View final
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    View(juce::Component& surface, const juce::String& componentID)
        : surface_(surface) {
        setComponentID(componentID);
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false); // a passing readout with nothing to press or focus: screen readers skip it
        setAlwaysOnTop(true);
        fade_.onFrame = [this] {
            if (fade_.alpha() <= 0.0f && !wanted_) {
                setVisible(false);
                glide_.clear();
                text_.clear();
            }
            repaint();
        };
        glide_.onDirty = [this](juce::Rectangle<int>) { place(); };
    }

    void paint(juce::Graphics& g) override {
        if (fade_.alpha() > 0.0f)
            drag_readout::paint(g, synth::theme::themeOf(surface_), getLocalBounds().toFloat(), text_, fade_.alpha());
    }

    void addTestModeState(juce::DynamicObject& into) const override {
        into.setProperty("pointerChip", wanted_ ? text_ : juce::String());
        into.setProperty("pointerChipAlpha", fade_.alpha());
        into.setProperty("pointerChipSpot", spot_);
    }

    /** A new side glides from where the chip is drawn now; following the pointer on one side is immediate. */
    void showAt(const juce::String& text, const PointerChipPlacement& to) {
        const bool appearing = !wanted_ && fade_.alpha() <= 0.0f;
        const auto drawnNow = getPosition().toFloat();
        const bool flipped = !appearing && to.spot != spot_;
        text_ = text;
        resting_ = to.bounds;
        spot_ = to.spot;
        if (appearing)
            glide_.clear();
        const bool appeared = !wanted_;
        wanted_ = true;
        setVisible(true);
        if (flipped)
            glide_.retarget(kGlideKey, drawnNow, resting_.getPosition().toFloat());
        place();
        toFront(false);
        if (appeared)
            drag_readout::fadeTo(fade_, true);
        repaint();
    }

    void hide() {
        if (!wanted_)
            return;
        wanted_ = false;
        drag_readout::fadeTo(fade_, false);
    }

    juce::Component& surface_;
    juce::String text_;
    juce::Rectangle<int> resting_;
    int spot_ = 0;
    bool wanted_ = false;
    ShownFade fade_{*this};
    KeyedPointTween glide_{*this};

private:
    void place() {
        const auto at = glide_.drawnAt(kGlideKey, resting_.getPosition().toFloat()).roundToInt();
        setBounds(resting_.withPosition(at)); // whole pixels: text never shimmers
    }
};

PointerChip::PointerChip(juce::Component& surface, const juce::String& componentID)
    : surface_(surface)
    , componentID_(componentID) {}

PointerChip::~PointerChip() = default;

void PointerChip::beginDrag() { tipBlock_.set(true); }

void PointerChip::show(const juce::String& text, juce::Point<float> pointer, juce::Rectangle<float> avoid) {
    if (text.isEmpty()) {
        hide();
        return;
    }
    juce::Component* top = surface_.getTopLevelComponent();
    const auto at = top->getLocalPoint(&surface_, pointer).roundToInt();
    const auto clear = top->getLocalArea(&surface_, avoid).getSmallestIntegerContainer();
    const auto size = drag_readout::boxSize(synth::theme::themeOf(surface_), text);
    showAt(text, placePointerChip(size, at, cursorBounds(surface_, at), clear, top->getLocalBounds()));
}

void PointerChip::showAt(const juce::String& text, const PointerChipPlacement& to) {
    if (view_ == nullptr)
        view_ = std::make_unique<View>(surface_, componentID_);
    // Looked up on every show: a surface can move into its own window between drags.
    juce::Component* top = surface_.getTopLevelComponent();
    if (view_->getParentComponent() != top)
        top->addChildComponent(*view_);
    view_->glide_.forceAnimateForTest(animateGlide_);
    view_->showAt(text, to);
}

void PointerChip::hide() {
    if (view_ != nullptr)
        view_->hide();
}

void PointerChip::endDrag() {
    hide();
    tipBlock_.set(false);
}

bool PointerChip::isShown() const noexcept { return view_ != nullptr && view_->wanted_; }
juce::String PointerChip::getText() const { return view_ != nullptr ? view_->text_ : juce::String(); }
float PointerChip::getAlpha() const noexcept { return view_ != nullptr ? view_->fade_.alpha() : 0.0f; }
juce::Component* PointerChip::getComponent() const noexcept { return view_.get(); }

void PointerChip::stepFadeForTest(double ms) {
    if (view_ != nullptr)
        view_->fade_.stepForTest(ms);
}

void PointerChip::animateGlideForTest(bool animate) { animateGlide_ = animate; }

void PointerChip::stepGlideForTest(double ms) {
    if (view_ != nullptr)
        view_->glide_.stepForTest(ms);
}

} // namespace synth::ui
