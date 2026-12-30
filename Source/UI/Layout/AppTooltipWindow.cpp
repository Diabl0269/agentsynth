#include "UI/Layout/AppTooltipWindow.h"

#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/HoverTipBlock.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/TooltipAnchor.h"
#include <algorithm>

namespace synth::ui {

namespace pm = popup_motion;

namespace {
constexpr int kLeftWindowCheckMs = 123; // juce's own look at the pointer
} // namespace

// The leaving tooltip: juce has already hidden the real one, so a click-through copy fades out in its place.
class AppTooltipWindow::Ghost final : public juce::Component {
public:
    Ghost(juce::String text, juce::Rectangle<int> bounds, float startAlpha)
        : text_(std::move(text))
        , startAlpha_(startAlpha)
        , updater_(this) {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setOpaque(false);
        setAlwaysOnTop(true);
        setBounds(bounds);
        setAlpha(startAlpha_);
    }

    ~Ghost() override { driver_.stop(updater_); }

    /** Adds the ghost beside the window and starts it leaving. */
    void leave(juce::Component& parent) {
        driver_.stop(updater_);
        parent.addAndMakeVisible(this);
        toFront(false);
        fadeAway();
    }

    /** The same, for the ghost of a tip that is its own desktop window (a pop-up menu's). */
    void leaveOnDesktop() {
        driver_.stop(updater_);
        addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks |
                     juce::ComponentPeer::windowIgnoresKeyPresses);
        setVisible(true);
        fadeAway();
    }

    void fadeAway() {
        driver_.start(
            updater_, pm::durationMs(pm::Phase::Out, prefersReducedMotion()),
            [](float t) { return pm::ease(pm::Phase::Out, t); },
            [this](float e) { setAlpha(startAlpha_ * pm::frameAt(pm::Phase::Out, e, {0, 0}, true).alpha); },
            [this] { finish(); });
        leaving_ = true;
    }

    /** Takes the ghost off screen at once (a new tip is arriving, or the window is going). */
    void stop() {
        driver_.stop(updater_);
        finish();
    }

    bool isLeaving() const noexcept { return leaving_; }

    const juce::String& text() const noexcept { return text_; }

    /** Shows or moves the keyboard's tip: a new one fades in, one already up changes in place. */
    void enter(juce::Component& parent, const juce::String& text, juce::Rectangle<int> bounds, bool animate) {
        const bool wasUp = getParentComponent() == &parent && !leaving_;
        driver_.stop(updater_);
        leaving_ = false;
        text_ = text;
        setBounds(bounds);
        parent.addAndMakeVisible(this);
        toFront(false);
        repaint();
        startAlpha_ = 1.0f;
        if (wasUp || !animate) {
            setAlpha(1.0f);
            return;
        }
        setAlpha(0.0f);
        driver_.start(
            updater_, pm::durationMs(pm::Phase::In, prefersReducedMotion()),
            [](float t) { return pm::ease(pm::Phase::In, t); },
            [this](float e) { setAlpha(pm::frameAt(pm::Phase::In, e, {0, 0}, true).alpha); },
            [this] { setAlpha(1.0f); });
    }

    void paint(juce::Graphics& g) override { getLookAndFeel().drawTooltip(g, text_, getWidth(), getHeight()); }

private:
    // Never stops the driver: the animator calls this from inside its own completion callback.
    void finish() {
        leaving_ = false;
        setVisible(false);
        if (auto* parent = getParentComponent())
            parent->removeChildComponent(this);
        else if (isOnDesktop())
            removeFromDesktop();
    }

    juce::String text_;
    float startAlpha_;
    bool leaving_ = false;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
};

// A 1x1 child that carries the id and the state test mode reads: the window's text and placement.
class AppTooltipWindow::StateChild final
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit StateChild(const AppTooltipWindow& window)
        : window_(window) {
        setComponentID("tooltipWindow");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setBounds(0, 0, 1, 1);
    }
    void addTestModeState(juce::DynamicObject& into) const override { window_.addTestModeState(into); }

private:
    const AppTooltipWindow& window_;
};

AppTooltipWindow::AppTooltipWindow(juce::Component* parent, juce::ApplicationProperties* appProperties,
                                   int millisecondsBeforeTipAppears)
    : juce::TooltipWindow(parent, millisecondsBeforeTipAppears)
    , appProperties_(appProperties)
    , updater_(this) {
    setOpaque(false); // it fades, and its corners are rounded: nothing behind it may be assumed
    stateChild_ = std::make_unique<StateChild>(*this);
    if (parent != nullptr)
        parent->addAndMakeVisible(*stateChild_); // beside the window: it is hidden whenever no tip shows
}

AppTooltipWindow::~AppTooltipWindow() {
    if (auto* host = stateChild_->getParentComponent())
        host->removeChildComponent(stateChild_.get());
    destroying_ = true; // the base class hides the tip as it goes: no ghost for that
    driver_.stop(updater_);
    if (ghost_ != nullptr)
        ghost_->stop();
    if (focusTip_ != nullptr)
        focusTip_->stop();
}

bool AppTooltipWindow::showFocusTip(juce::Component& row, juce::Component& mark, const juce::String& text) {
    auto* parent = getParentComponent();
    if (parent == nullptr || text.isEmpty() || suppresses(mark) || hoverTipsBlocked()) {
        hideFocusTip(row);
        return false;
    }
    hideTip(); // one tip at a time
    const auto area = parent->getLocalBounds();
    const auto size = getLookAndFeel().getTooltipBounds(text, {0, 0}, area);
    const auto bounds = tooltip_anchor::placeAvoiding(
        {size.getWidth(), size.getHeight()}, parent->getLocalArea(&row, row.getLocalBounds()),
        parent->getLocalArea(&mark, mark.getLocalBounds()).getCentreX() - size.getWidth() / 2, area);
    if (focusTip_ == nullptr)
        focusTip_ = std::make_unique<Ghost>(text, bounds, 1.0f);
    focusRow_ = &row;
    focusPointer_ = pointerPosition();
    focusTip_->enter(*parent, text, bounds, shouldAnimate());
    return true;
}

bool AppTooltipWindow::hideFocusTip(const juce::Component& row) {
    if (focusRow_ != &row || focusTip_ == nullptr)
        return false;
    focusRow_ = nullptr;
    auto* parent = focusTip_->getParentComponent();
    if (parent != nullptr && shouldAnimate())
        focusTip_->leave(*parent);
    else
        focusTip_->stop();
    return true;
}

juce::String AppTooltipWindow::focusTipText() const {
    return focusRow_ != nullptr && focusTip_ != nullptr ? focusTip_->text() : juce::String();
}

namespace {
std::optional<juce::Point<int>> syntheticPointer() { return syntheticPointerPosition(); }
} // namespace

juce::Point<float> AppTooltipWindow::pointerIn(const juce::Component& c) {
    return synth::ui::pointerIn(c).toFloat(); // the free function (PointerState.h), not this member
}

// juce puts the tip where it read the OS cursor, just before this call: with a synthetic pointer set, put it at that
// pointer instead (juce's own placement rule, so the tip clears the pointer the same way).
void AppTooltipWindow::moved() {
    placeAtSyntheticPointer();
    placeBesideAnchor();
}

// A component under the pointer that names an area to keep clear (tooltip_anchor::kKeepClearProperty) gets its tip
// below that area at the pointer's x, in the window's own coordinates (the pointer is the synthetic one in test mode,
// else the OS's).
void AppTooltipWindow::placeBesideAnchor() {
    auto* parent = getParentComponent();
    auto* owner = tipComponent_.getComponent();
    if (replacing_ || owner == nullptr || !owner->getProperties()[tooltip_anchor::kKeepClearProperty] ||
        parent == nullptr || lastTip_.isEmpty())
        return;
    const juce::ScopedValueSetter<bool> guard(replacing_, true);
    const auto avoid = parent->getLocalArea(nullptr, owner->localAreaToGlobal(owner->getLocalBounds()));
    const auto pointer = pointerPosition();
    const auto size = getLookAndFeel().getTooltipBounds(lastTip_, {0, 0}, parent->getLocalBounds());
    setBounds(tooltip_anchor::placeAvoiding({size.getWidth(), size.getHeight()}, avoid,
                                            parent->getLocalPoint(nullptr, pointer).x, parent->getLocalBounds()));
}

void AppTooltipWindow::placeAtSyntheticPointer() {
    const auto pointer = syntheticPointer();
    auto* parent = getParentComponent();
    if (replacing_ || !pointer || lastTip_.isEmpty())
        return;
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (parent == nullptr && display == nullptr)
        return;
    const juce::ScopedValueSetter<bool> guard(replacing_, true);
    setBounds(getLookAndFeel().getTooltipBounds(lastTip_,
                                                parent != nullptr ? parent->getLocalPoint(nullptr, *pointer) : *pointer,
                                                parent != nullptr ? parent->getLocalBounds() : display->userArea));
}

void AppTooltipWindow::addTestModeState(juce::DynamicObject& into) const {
    constexpr int kReach = 40; // a tip sits 24 px right of, or 12 px left of, the pointer and 6 px beside it
    const bool shown = isVisible() && !lastTip_.isEmpty();
    into.setProperty("tipText", shown ? lastTip_ : focusTipText());
    bool atPointer = true;
    if (const auto pointer = syntheticPointer(); shown && pointer && getParentComponent() != nullptr)
        atPointer = getBounds().expanded(kReach).contains(getParentComponent()->getLocalPoint(nullptr, *pointer));
    into.setProperty("tipAtPointer", atPointer);
}

bool AppTooltipWindow::areInfoTooltipsOn() const {
    if (appProperties_ == nullptr || appProperties_->getUserSettings() == nullptr)
        return true;
    return appProperties_->getUserSettings()->getBoolValue(kShowInfoTooltipsKey, true);
}

bool AppTooltipWindow::suppresses(const juce::Component& c) const {
    return !isHelperTooltip(c) && !areInfoTooltipsOn();
}

namespace {
int& hoverTipBlocks() {
    static int count = 0;
    return count;
}
} // namespace

void AppTooltipWindow::blockHoverTips(bool block) noexcept {
    hoverTipBlocks() = std::max(0, hoverTipBlocks() + (block ? 1 : -1));
}

bool AppTooltipWindow::hoverTipsBlocked() noexcept { return hoverTipBlocks() > 0; }

void HoverTipBlock::set(bool block) noexcept {
    if (block == held_)
        return;
    held_ = block;
    AppTooltipWindow::blockHoverTips(block);
}

juce::String AppTooltipWindow::withoutDrawnName(const juce::Component& c, const juce::String& tip) {
    const auto name = c.getProperties()[kNameDrawnBeside].toString();
    if (name.isEmpty() || !tip.startsWith(name))
        return tip;
    auto rest = tip.substring(name.length());
    if (rest.startsWith(" - "))
        return rest.substring(3);
    if (rest.startsWith("\n"))
        return rest.substring(1);
    return rest.isEmpty() ? juce::String() : tip;
}

// juce hides a tip on a press, but a pointer that moves on over another component during a held drag within half a
// second of the press gets that component's tip at once; with a gesture's own readout up, that is a second readout.
juce::String AppTooltipWindow::getTipFor(juce::Component& c) {
    tipComponent_ = &c;
    // juce shows the tip under a resting mouse again by itself, which would take the keyboard's tip away.
    if (hoverTipsBlocked() || (focusRow_ != nullptr && pointerPosition() == focusPointer_))
        return {};
    // No new tip while a button is held. juce keeps the pressed component as the one "under the mouse" through a drag
    // and shows its tip once the pointer rests half a second, reading rest from the OS cursor (which test-mode input
    // never moves) and placing the tip beside the pointer, where it takes the drop: the window is a hit-tested sibling,
    // so the target under it is lost and the drag ends with no drop.
    if (isAnyMouseButtonDown())
        return {};
    auto* client = appInFrontForTest_ ? dynamic_cast<juce::TooltipClient*>(&c) : nullptr;
    auto tip = withoutDrawnName(c, client != nullptr ? client->getTooltip() : juce::TooltipWindow::getTipFor(c));
    if (tip.isEmpty())
        return tip;
    if (suppresses(c))
        return {};
    lastTip_ = tip;
    return tip;
}

void AppTooltipWindow::paintOverChildren(juce::Graphics&) {
    shownTip_ = lastTip_;
    shownBounds_ = getBounds();
}

juce::String AppTooltipWindow::leavingTipTextForTest() const {
    return hasLeavingGhostForTest() ? ghost_->text() : juce::String();
}

juce::Rectangle<int> AppTooltipWindow::leavingTipBoundsForTest() const {
    return hasLeavingGhostForTest() ? ghost_->getBounds() : juce::Rectangle<int>();
}

bool AppTooltipWindow::isFading() const noexcept { return fadingIn_ || hasLeavingGhostForTest(); }

bool AppTooltipWindow::hasLeavingGhostForTest() const noexcept { return ghost_ != nullptr && ghost_->isLeaving(); }

bool AppTooltipWindow::shouldAnimate() const {
    // Once juce has hidden the tip it is no longer "showing" itself, so ask the window it lives in.
    const auto* host = getParentComponent();
    return PopupMotion::isEnabled() &&
           (animateOffScreen_ || isShowing() || hostShowingForTest_ || (host != nullptr && host->isShowing()));
}

void AppTooltipWindow::visibilityChanged() {
    if (destroying_)
        return;
    if (isVisible()) {
        if (focusRow_ != nullptr)
            hideFocusTip(*focusRow_);
        placeAtSyntheticPointer(); // a tip shown again where juce had it before does not move, so moved() is not called
        placeBesideAnchor();
        beginFadeIn();
        leftWindowCheck_.startTimer(kLeftWindowCheckMs);
    } else {
        leftWindowCheck_.stopTimer();
        beginFadeOut();
    }
}

// juce looks at a tip only while the pointer is over the tip's own window or over none of the app's: one that goes from
// a popover straight onto the window behind it left the tip up, with the text of the moment it left.
void AppTooltipWindow::hideWhenPointerIsInAnotherWindow() {
    const auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    if (getParentComponent() != nullptr && under != nullptr && under->getPeer() != getPeer())
        hideTip();
}

void AppTooltipWindow::applyFadeInFrameForTest(float eased) {
    setAlpha(pm::frameAt(pm::Phase::In, juce::jlimit(0.0f, 1.0f, eased), {0, 0}, true).alpha);
}

void AppTooltipWindow::beginFadeIn() {
    if (ghost_ != nullptr)
        ghost_->stop(); // the previous tip is still leaving: this one replaces it
    driver_.stop(updater_);
    fadingIn_ = false;
    if (!shouldAnimate()) {
        setAlpha(1.0f);
        return;
    }
    fadingIn_ = true;
    setAlpha(0.0f); // frame 0 before the first VBlank can show the tip whole
    driver_.start(
        updater_, pm::durationMs(pm::Phase::In, prefersReducedMotion()),
        [](float t) { return pm::ease(pm::Phase::In, t); },
        [this](float e) { setAlpha(pm::frameAt(pm::Phase::In, e, {0, 0}, true).alpha); },
        [this] {
            setAlpha(1.0f);
            fadingIn_ = false;
        });
}

void AppTooltipWindow::beginFadeOut() {
    const float startAlpha = getAlpha();
    driver_.stop(updater_);
    fadingIn_ = false;
    setAlpha(1.0f); // hidden now; the next showing starts from its own frame 0
    auto* parent = getParentComponent();
    const bool painted = shownTip_.isNotEmpty();
    const auto text = painted ? shownTip_ : lastTip_;
    const auto bounds = painted ? shownBounds_ : getBounds();
    shownTip_.clear();
    // A parentless tip has no window to ask whether it is on screen; juce only hides one that was.
    const bool animate = parent != nullptr ? shouldAnimate() : PopupMotion::isEnabled();
    if (text.isEmpty() || startAlpha <= 0.0f || !animate)
        return;
    ghost_ = std::make_unique<Ghost>(text, bounds, startAlpha);
    if (parent != nullptr)
        ghost_->leave(*parent);
    else
        ghost_->leaveOnDesktop();
}

} // namespace synth::ui
