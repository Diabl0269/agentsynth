// The frame's placement, painting and the outside-click / app-deactivated closes (see the header).

#include "ModDotPanelFrame.h"

#include "ModDotCanvasPicker.h"
#include "TestMode/AutomationHiding.h"
#include "UI/Graph/CanvasPick/PickThroughVeil.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/PressBeneath.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kPickingAlpha = 0.4f; // the panel while a canvas pick runs: what it covers shows through
} // namespace

// Everything the window draws: the shadow, the fill and outline, and the panel on top. It fills the frame and takes
// the same clicks (the panel and its arrow only), so scaling it scales the whole picture.
class ModDotPanelFrame::Body final : public juce::Component {
public:
    explicit Body(const juce::Path& outline)
        : outline_(outline) {
        setOpaque(false);
        setWantsKeyboardFocus(false);
    }

    bool hitTest(int x, int y) override { return outline_.contains((float)x, (float)y); }

    void outlineChanged(bool arrowOnLeft) {
        arrowOnLeft_ = arrowOnLeft;
        shadow_ = {};
        repaint();
    }

    void paint(juce::Graphics& g) override {
        if (shadow_.isNull())
            shadow_ = makeShadow();
        g.drawImageAt(shadow_, 0, 0);
        synth::theme::paintPopoverPanel(g, outline_, synth::theme::themeOf(*this));
    }

private:
    // Kept as a picture, since the grow repaints it every frame. The window ends at the dot on the arrow's side, closer
    // than the shadow reaches, so there it fades to nothing instead of being cut in a straight line.
    juce::Image makeShadow() const {
        juce::Image image(juce::Image::ARGB, juce::jmax(1, getWidth()), juce::jmax(1, getHeight()), true);
        {
            juce::Graphics g(image);
            synth::theme::drawPopoverShadow(g, outline_);
        }
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readWrite);
        for (int i = 0; i < juce::jmin(kArrowSideMargin, image.getWidth()); ++i) {
            const int x = arrowOnLeft_ ? i : image.getWidth() - 1 - i;
            for (int y = 0; y < image.getHeight(); ++y)
                pixels.setPixelColour(
                    x, y, pixels.getPixelColour(x, y).withMultipliedAlpha((float)i / (float)kArrowSideMargin));
        }
        return image;
    }

    const juce::Path& outline_;
    juce::Image shadow_;
    bool arrowOnLeft_ = true;
};

ModDotPanelFrame::ModDotPanelFrame(std::unique_ptr<juce::Component> content, juce::Component& anchor,
                                   juce::Rectangle<int> dot, juce::Rectangle<int> area)
    : content_(std::move(content))
    , anchor_(&anchor)
    , area_(area)
    , dot_(dot) {
    setOpaque(false);
    setWantsKeyboardFocus(false);
    setTitle(content_->getTitle());
    synth::theme::markPopoverSurface(*this);
    body_ = std::make_unique<Body>(outline_);
    addAndMakeVisible(*body_);
    body_->addAndMakeVisible(*content_);
    fadedBack_.onFrame = [this] { body_->setAlpha(1.0f - (1.0f - kPickingAlpha) * fadedBack_.value()); };
    content_->sendLookAndFeelChange(); // its colours were read before it was in a popover
    content_->addComponentListener(this);
    reposition();
}

ModDotPanelFrame::~ModDotPanelFrame() {
    veil_.reset();
    retiredVeil_.reset();
    tooltipWindow_.reset();
    content_->removeComponentListener(this);
    if (listening_)
        juce::Desktop::getInstance().removeGlobalMouseListener(this);
}

int ModDotPanelFrame::maxContentHeight() const { return modDotPanel::maxPanelHeight(area_); }

// The panel is placed from the dot and its current size (all in the space the frame's own bounds are in: the screen
// for a window), then the frame (panel plus its transparent margin) is moved there, so the arrow tip lands exactly on
// the dot's centre line whatever the panel's height.
void ModDotPanelFrame::reposition() {
    const auto outer = modDotPanel::place(dot_, {content_->getWidth(), content_->getHeight()}, area_);
    const auto frame = marginsFor(outer.arrowOnLeft).addedTo(outer.panel);
    setBounds(frame);
    const auto origin = frame.getPosition();
    local_ = outer;
    local_.panel = outer.panel.translated(-origin.x, -origin.y);
    local_.tipX -= origin.x;
    local_.tipY -= origin.y;
    content_->setTopLeftPosition(local_.panel.getPosition());
    outline_ = modDotPanel::outline(local_);
    body_->outlineChanged(local_.arrowOnLeft);
}

juce::BorderSize<int> ModDotPanelFrame::marginsFor(bool arrowOnLeft) {
    return {kShadow, arrowOnLeft ? kArrowSideMargin : kShadow, kShadow, arrowOnLeft ? kShadow : kArrowSideMargin};
}

juce::Component& ModDotPanelFrame::body() noexcept { return *body_; }

void ModDotPanelFrame::resized() {
    if (body_ != nullptr)
        body_->setBounds(getLocalBounds());
    if (veil_ != nullptr)
        veil_->setBounds(getLocalBounds());
}

void ModDotPanelFrame::componentMovedOrResized(juce::Component& component, bool, bool wasResized) {
    if (&component == content_.get() && wasResized)
        reposition();
}

void ModDotPanelFrame::installTooltipWindow(juce::ApplicationProperties* appProperties) {
    tooltipWindow_ = std::make_unique<AppTooltipWindow>(this, appProperties);
}

void ModDotPanelFrame::showOnDesktop() {
    addToDesktop(juce::ComponentPeer::windowIsTemporary);
    reposition();
    PopupMotion::attach(*this, motionStyle());
    setVisible(true);
    toFront(true);
    juce::Desktop::getInstance().addGlobalMouseListener(this);
    listening_ = true;
    startTimer(200);
}

// Grows out of the dot: the body scales from 40% about the dot's centre with a 3% overshoot while it fades in, and
// shrinks back toward it on the way out. The window itself does not slide: the scale already moves the panel.
popup_motion::Style ModDotPanelFrame::motionStyle() const {
    auto style = popup_motion::growStyle();
    style.anchor = [dot = dot_] { return dot.getCentre(); };
    style.body = [this]() -> juce::Component* { return body_.get(); };
    // The dot's centre in the body's parent space (the frame's own): the dot is in the space the frame's bounds are in.
    style.bodyPivot = [this] { return (dot_.getCentre() - getPosition()).toFloat(); };
    return style;
}

// The dot was clicked again while the panel fades out: end the fade at once (the new panel takes over the spot).
void ModDotPanelFrame::finishClosingNow() {
    if (!closing_)
        return;
    setVisible(false); // the pending close then runs onClosed on the next turn
}

void ModDotPanelFrame::close() {
    if (closing_)
        return;
    closing_ = true;
    pickTipBlock_.set(false); // a pick ends with its panel, not with the end of the fade
    stopTimer();
    juce::Component::SafePointer<ModDotPanelFrame> self(this);
    PopupMotion::dismiss(*this, [self] {
        if (self == nullptr)
            return;
        self->setVisible(false);
        if (self->onClosed)
            self->onClosed();
    });
}

// A press anywhere that is not this window or the dot (or the jack region) closes the panel; the owner's own click
// toggles it.
// A press on the frame itself is in its transparent margin (the panel and its arrow are the body's): that is outside
// the panel too, so on its release the panel closes and the click lands on what is under it. The frame hears its own
// press twice (as the component and as a global listener); holding it is the same either way.
void ModDotPanelFrame::mouseDown(const juce::MouseEvent& e) {
    if (closing_ || e.eventComponent == nullptr)
        return;
    if (e.eventComponent == this) {
        if (!keepOpenOnOutsideClick || !keepOpenOnOutsideClick())
            pressOutside().pressed(e);
        return;
    }
    if (e.eventComponent->getTopLevelComponent() == getTopLevelComponent())
        return;
    // The press that ends a canvas pick reaches this after the pick is over: it is the pick, not a click away.
    if (dynamic_cast<ModDotCanvasPicker*>(e.eventComponent) != nullptr)
        return;
    // A question a row raised ("Remove LFO 2?") is answered without losing the list it came from.
    if (auto* modal = juce::Component::getCurrentlyModalComponent();
        modal != nullptr && (e.eventComponent == modal || modal->isParentOf(e.eventComponent)))
        return;
    if (keepOpenOnOutsideClick && keepOpenOnOutsideClick())
        return;
    if (keepOpenOnPressAt && keepOpenOnPressAt(e.getScreenPosition()))
        return;
    if (anchorIsRegion_) {
        if (dot_.contains(e.getScreenPosition()))
            return;
    } else if (auto* anchor = anchor_.getComponent();
               anchor != nullptr && (e.eventComponent == anchor || anchor->isParentOf(e.eventComponent))) {
        return;
    }
    close();
}

PressOutsideShape& ModDotPanelFrame::pressOutside() {
    if (pressOutsideShape_ == nullptr)
        pressOutsideShape_ = std::make_unique<PressOutsideShape>();
    return *pressOutsideShape_;
}

void ModDotPanelFrame::beginPickThrough(ModDotCanvasPicker& picker, juce::Component& button) {
    veil_ = std::make_unique<PickThroughVeil>(picker, button);
    addAndMakeVisible(*veil_);
    veil_->setBounds(getLocalBounds());
    // juce leaves a tip up once the pointer moves on to another window, so the button's own would lie over the canvas
    // and then over the panel for good.
    pickTipBlock_.set(true);
    if (tooltipWindow_ != nullptr)
        tooltipWindow_->hideTip();
    fadedBack_.setShown(true);
    body_->setAlpha(1.0f - (1.0f - kPickingAlpha) * fadedBack_.value());
}

void ModDotPanelFrame::endPickThrough() {
    if (veil_ == nullptr)
        return;
    removeChildComponent(veil_.get());
    retiredVeil_ = std::move(veil_);
    pickTipBlock_.set(false);
    fadedBack_.setShown(false);
    body_->setAlpha(1.0f - (1.0f - kPickingAlpha) * fadedBack_.value());
}

void ModDotPanelFrame::mouseUp(const juce::MouseEvent& e) {
    if (e.eventComponent != this || !pressOutside().released() || closing_)
        return;
    close();
    pressOutside().land(*this);
}

// Like a call-out, the panel does not outlive the app being in front.
void ModDotPanelFrame::timerCallback() {
    if (!synth::testmode::appIsInFront())
        close();
}

bool ModDotPanelFrame::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey)
        return onAppShortcut && onAppShortcut(key);
    if (!escapeGoesElsewhere || !escapeGoesElsewhere())
        close();
    return true;
}

// The whole window takes the press, the transparent margin too: a press there reached no component and was swallowed
// by the window. mouseDown sorts it by the body's outline.
bool ModDotPanelFrame::hitTest(int, int) { return true; }

} // namespace synth::ui
