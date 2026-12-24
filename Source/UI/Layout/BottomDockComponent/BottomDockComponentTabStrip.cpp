// Concern: BottomDockComponent tab strip -- tab buttons and layout, drag-to-reorder, painting, keyboard and
// screen-reader access.
#include "BottomDockComponent.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReadOnlyTextValue.h"
#include "UI/Layout/ReorderDrag/ReorderLiftLook.h"
#include "UI/Layout/TabStripKeys.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// How far above its slot a dragged tab is drawn. The tab row starts PanelResizeHandle::kHeight (5)
// px below the dock's top edge, so a 4 px lift keeps the lifted tab and its 1 px shadow inside the
// dock's own bounds.
constexpr int kLiftedTabRise = 4;
constexpr float kLiftedTabRadius = 4.0f;
constexpr float kLiftedTabOpacity = 0.95f;

// The icon row at a tab's right edge: buttons `kTabIconGap` apart, inside the tab's content inset (the ring's margin)
// on every side. The swap icon is rightmost, the detach icon sits immediately to its left.
constexpr int kTabIconWidth = 22;
constexpr int kTabIconGap = 2;
// The label keeps the size it had in the 19 px tab before the strip grew to make room for the ring.
constexpr float kTabLabelFontHeight = 13.0f;

// A tab as a screen reader meets it: the shared role/name/selected data, plus a press that selects it.
// The state is read live, since the handler outlives every tab switch.
class DockTabHandler : public juce::AccessibilityHandler {
public:
    DockTabHandler(juce::Button& button, std::function<BottomDockComponent::TabAccessibility()> describe)
        : juce::AccessibilityHandler(button, describe().role,
                                     juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press,
                                                                            [&button] {
                                                                                if (button.onClick)
                                                                                    button.onClick();
                                                                            }))
        , describe_(std::move(describe)) {}

    juce::AccessibleState getCurrentState() const override {
        const auto state = juce::AccessibilityHandler::getCurrentState().withSelectable().withCheckable();
        return describe_().selected ? state.withSelected().withChecked() : state;
    }

private:
    std::function<BottomDockComponent::TabAccessibility()> describe_;
};
} // namespace

// The focus ring sits on the tab's own edge with a gap band inside it (paintTabFocusRing); everything the tab shows
// sits inside both, so the ring, which has the tab's own rounded shape, never touches the label or an icon.
int BottomDockComponent::tabContentInset(const synth::theme::Theme& theme) {
    return (int)std::ceil(synth::ui::focusRingThickness(theme) + kFocusFillGap);
}

// Lays the icons out right to left inside the content inset, then tells the look-and-feel how much of the tab's edges
// the label must leave free: the label ellipsises in what remains, so the icons are never what gives way on a narrow
// tab.
void BottomDockComponent::DockTabButton::resized() {
    using synth::theme::AppLookAndFeel;
    const int inset = tabContentInset(synth::theme::themeOf(*this));
    juce::Component* const icons[] = {&swapIcon_, &detachIcon_};
    int right = getWidth() - inset;
    for (auto* icon : icons) {
        icon->setBounds(right - kTabIconWidth, inset, kTabIconWidth, juce::jmax(0, getHeight() - 2 * inset));
        right -= kTabIconWidth + kTabIconGap;
    }
    const int reserved = getWidth() - right - kTabIconGap;
    getProperties().set(synth::ui::kFocusFillHasOwnBandProperty, true); // paintTabFocusRing draws the band
    getProperties().set(AppLookAndFeel::kTextInsetRightProperty, reserved);
    getProperties().set(AppLookAndFeel::kTextInsetLeftProperty, inset);
    getProperties().set(AppLookAndFeel::kTextFontHeightProperty, kTabLabelFontHeight);
}

// The pointer's x in dock coordinates, read straight from the event: JUCE re-derives
// getMouseDownPosition() in the event component's CURRENT local space, and the pressed button moves
// under the pointer as tabs shift, so only a value captured once (and converted here) stays true.
float BottomDockComponent::pointerXInDock(const juce::MouseEvent& e) { return e.getEventRelativeTo(this).position.x; }

// Captures everything the gesture needs at press time, while the tabs are still where the user
// grabbed them: the offered tabs and their extents, and the grab offset inside the pressed tab.
void BottomDockComponent::beginTabDrag(Tab tab, const juce::MouseEvent& e) {
    reorderFrames_.stop();
    reorderCancelKey_.disarm();
    tabDragCancelled_ = false;
    setLiftedTab(std::nullopt);
    reorderTabs_.clear();
    std::vector<ReorderDragAnimator::Slot> slots;
    int pressedKey = -1;
    for (Tab t : tabModel_.getOrder()) {
        if (!isTabOfferedInStrip(t))
            continue;
        if (t == tab)
            pressedKey = static_cast<int>(reorderTabs_.size());
        const auto bounds = buttonForTab(t).getBounds();
        reorderTabs_.push_back(t);
        slots.push_back({static_cast<float>(bounds.getX()), static_cast<float>(bounds.getWidth())});
    }
    if (pressedKey < 0) {
        reorder_.cancel();
        return;
    }
    const float pointer = pointerXInDock(e);
    reorder_.begin(slots, pressedKey, pointer - slots[static_cast<size_t>(pressedKey)].start, pointer,
                   isShowing() || reorderAnimateOffScreenForTest_);
}

void BottomDockComponent::dragTab(const juce::MouseEvent& e) {
    if (!reorder_.dragTo(pointerXInDock(e)))
        return;
    setLiftedTab(reorderTabs_[static_cast<size_t>(reorder_.getDraggedKey())]);
    if (!reorderCancelKey_.isArmed())
        reorderCancelKey_.arm(*this, [this] { cancelTabDrag(); });
    startReorderFramesIfNeeded();
    applyReorderOffsets();
}

// A frame pump runs only while a tween is in flight; once the tabs are at rest there is no timer
// and no repaint until the next pointer event.
void BottomDockComponent::startReorderFramesIfNeeded() {
    if (reorder_.getTweenGeneration() == reorderGenerationSeen_)
        return;
    reorderGenerationSeen_ = reorder_.getTweenGeneration();
    if (reorder_.needsFrames())
        reorderFrames_.runElapsed(ReorderDragAnimator::kMakeRoomMs + 20.0, [this](double elapsedMs) {
            reorder_.paceTo(elapsedMs);
            onReorderFrame();
        });
}

void BottomDockComponent::onReorderFrame() {
    reorder_.finishIfSettled();
    if (reorder_.isReordering()) {
        applyReorderOffsets();
        return;
    }
    setLiftedTab(std::nullopt);
    layoutTabButtons();
    repaint(0, 0, getWidth(), kTabStripHeight);
}

void BottomDockComponent::applyReorderOffsets() {
    if (!reorder_.isReordering())
        return;
    std::vector<Tab> offered;
    for (Tab t : tabModel_.getOrder())
        if (isTabOfferedInStrip(t))
            offered.push_back(t);
    if (offered.size() != reorderTabs_.size()) { // a tab was detached or redocked mid-gesture
        reorder_.cancel();
        setLiftedTab(std::nullopt);
        layoutTabButtons();
        return;
    }
    for (size_t key = 0; key < reorderTabs_.size(); ++key) {
        auto& button = buttonForTab(reorderTabs_[key]);
        button.setTopLeftPosition(static_cast<int>(std::lround(reorder_.getLayoutStart(static_cast<int>(key)))),
                                  button.getY());
    }
    repaint(0, 0, getWidth(), kTabStripHeight);
}

// The order is committed only here, on release: while dragging, the strip order never changes and the
// neighbours merely glide aside. The main view and detached tabs keep their slots in the order; only
// the offered tabs are permuted among the positions they occupy.
void BottomDockComponent::commitTabDrag() {
    const auto& tabOrder = tabModel_.getOrder();
    std::vector<Tab> offered;
    std::vector<size_t> positions;
    for (size_t i = 0; i < tabOrder.size(); ++i)
        if (isTabOfferedInStrip(tabOrder[i])) {
            offered.push_back(tabOrder[i]);
            positions.push_back(i);
        }
    if (offered != reorderTabs_) { // a tab was detached mid-drag: abandon the gesture
        reorder_.cancel();
        setLiftedTab(std::nullopt);
        resized();
        return;
    }

    const auto order = reorder_.getNewOrder();
    bool changed = false;
    for (size_t i = 0; i < positions.size(); ++i) {
        const Tab tab = reorderTabs_[static_cast<size_t>(order[i])];
        if (tabOrder[positions[i]] != tab) {
            tabModel_.setSlot(positions[i], tab);
            changed = true;
        }
    }
    // Each view keeps its own shortcut key, so a reorder changes only the strip.
    if (changed)
        persistTabOrder();

    layoutTabButtons();
    std::vector<float> finalStarts;
    for (Tab t : reorderTabs_)
        finalStarts.push_back(static_cast<float>(buttonForTab(t).getX()));
    reorder_.release(finalStarts);
    if (!reorder_.isReordering())
        setLiftedTab(std::nullopt);
    startReorderFramesIfNeeded();
    applyReorderOffsets();
    repaint(0, 0, getWidth(), kTabStripHeight);
}

// A cancelled gesture is over already; its mouse-up only has to swallow the click.
bool BottomDockComponent::endTabDrag() {
    reorderCancelKey_.disarm();
    if (tabDragCancelled_) {
        tabDragCancelled_ = false;
        return true;
    }
    if (!liftedTab_.has_value()) {
        reorder_.cancel();
        return false;
    }
    commitTabDrag();
    return true;
}

// Nothing is committed: the strip order was never touched, so the animator only has to glide everything
// back to the pickup layout, and nothing is persisted.
void BottomDockComponent::cancelTabDrag() {
    reorderCancelKey_.disarm();
    if (!reorder_.isReordering())
        return;
    tabDragCancelled_ = true;
    reorder_.abort();
    startReorderFramesIfNeeded();
    onReorderFrame();
}

namespace {
bool sameTabSet(std::vector<BottomDockComponent::Tab> a, std::vector<BottomDockComponent::Tab> b) {
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}
} // namespace

// Splits tabButtonsArea_ between the tabs currently offered (isTabOfferedInStrip -- skips a Mixer
// disabled by placement AND any detached tab); the last one absorbs the rounding remainder. A tab
// not offered is hidden outright -- it has left the strip.
void BottomDockComponent::layoutTabButtons() {
    const auto offered = offeredTabs();
    if (tabMotion_.isRunning() && offered != tabMotion_.getTarget())
        finishTabMotion(); // the set changed again mid-motion: land that one, then move on from there
    // A pure reorder (same tabs, new order) is no change of the set: the drag's own release glide moves the
    // buttons from where they were let go, and a tab motion here would first put them back in the old order.
    const bool setChanged = !sameTabSet(offered, laidOutTabs_);
    if (!tabMotion_.isRunning() && setChanged && !laidOutTabs_.empty() && !tabButtonsArea_.isEmpty() &&
        FadeVisibility::canAnimateIn(this))
        startTabMotion(laidOutTabs_, offered);
    if (tabMotion_.isRunning()) {
        placeTabsForMotion();
        return;
    }
    laidOutTabs_ = offered;
    auto tabStrip = tabButtonsArea_;
    for (size_t i = 0; i < offered.size(); ++i) {
        auto& button = buttonForTab(offered[i]);
        button.setVisible(true);
        button.setBounds(i + 1 == offered.size()
                             ? tabStrip
                             : tabStrip.removeFromLeft(tabStrip.getWidth() / (int)(offered.size() - i)));
    }
    for (Tab t : tabModel_.getOrder())
        if (!isTabOfferedInStrip(t))
            buttonForTab(t).setVisible(false);
}

void BottomDockComponent::resized() {
    // The grab strip runs the dock's full width along its top edge, OVERLAPPING the tab strip: the
    // strip keeps its full kTabStripHeight (the content below never moves), but its buttons are
    // laid out below the handle so a resize grab never lands on one.
    resizeHandle_.setBounds(0, 0, getWidth(), PanelResizeHandle::kHeight);

    auto bounds = getLocalBounds();
    auto tabStrip = bounds.removeFromTop(kTabStripHeight).withTrimmedTop(PanelResizeHandle::kHeight);

    // Whatever's left splits between the tabs currently offered, in the user's
    // (drag-to-reorder) strip order -- see layoutTabButtons(). A reorder in flight then shifts the
    // buttons to their animated places.
    tabButtonsArea_ = tabStrip;
    tabButtonsArea_.removeFromRight(getStripAccessoryBounds().getWidth());
    stripFocus_.setBounds(tabButtonsArea_);
    layoutTabButtons();
    applyReorderOffsets();

    // A host parented elsewhere (the main-area holder, the Mixer's Own-panel strip) is laid out by that
    // parent; sizing it to the dock here would leave it at the wrong size until the parent's next layout.
    for (auto* host : {&timelineHost_, &mixerHost_, &midiRemoteHost_})
        if (host->getParentComponent() == this)
            host->setBounds(bounds);
}

std::vector<BottomDockComponent::StripTab> BottomDockComponent::getStripTabs() {
    std::vector<StripTab> tabs;
    for (Tab t : tabModel_.getOrder())
        if (isTabOfferedInStrip(t))
            tabs.push_back({&buttonForTab(t), showActionIdForTab(t), buttonForTab(t).getButtonText()});
    return tabs;
}

void BottomDockComponent::DockTabButton::paint(juce::Graphics& g) {
    // The real tab steps aside for the dashed slot marker while it is the one being dragged.
    if (owner_.isTabLifted(tab_))
        owner_.paintTabSlot(g, getLocalBounds());
    else
        juce::TextButton::paint(g);
}

void BottomDockComponent::paintTabSlot(juce::Graphics& g, juce::Rectangle<int> bounds) const {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr)
        return;
    juce::Path outline;
    outline.addRoundedRectangle(bounds.toFloat().reduced(0.5f), kLiftedTabRadius);
    juce::Path dashed;
    const float dashLengths[] = {3.0f, 2.0f};
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashLengths, 2);
    g.setColour(lf->getTheme().colors.border);
    g.fillPath(dashed);
}

// Painted over the children so the lifted tab sits above every tab button and the resize handle.
// The rectangle is the dragged tab's own width, raised by kLiftedTabRise and placed where the
// animator says the dragged item is: at the pointer minus the grab offset while dragging, gliding
// into its slot after release. The raise and the shadow/border strength ease with getLift().
void BottomDockComponent::paintOverChildren(juce::Graphics& g) {
    paintTabFocusRing(g);
    paintIconFocusRing(g);
    if (!liftedTab_.has_value() || !reorder_.isReordering())
        return;
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr)
        return;
    auto& button = buttonForTab(*liftedTab_);
    const auto& c = lf->getTheme().colors;
    const float lift = reorder_.getLift();
    const auto tab = button.getBounds()
                         .withX(static_cast<int>(std::lround(reorder_.getDraggedStart())))
                         .toFloat()
                         .translated(0.0f, -kLiftedTabRise * lift);

    // The shadow, raised fill and accent border are the one look every reorder list lifts its row with
    // (it insets its body by 1 px, so it is given the tab grown by 0.5 px to land the outline on the tab's edge).
    g.beginTransparencyLayer(kLiftedTabOpacity);
    // The active tab keeps its active look (the look-and-feel's toggled-on fill and text); the others stay raised.
    const auto look = liftedButtonLook(button, c.surfaceHi, c.textPrimary);
    paintReorderLift(g, tab.expanded(0.5f), lift, look.fill, c.accent);
    g.setColour(look.text);
    g.setFont(lf->getTextButtonFont(button, button.getHeight()));
    auto textArea = tab.toNearestInt().reduced(4, 0);
    textArea.removeFromRight(
        static_cast<int>(button.getProperties()[synth::theme::AppLookAndFeel::kTextInsetRightProperty]));
    g.drawFittedText(button.getButtonText(), textArea, juce::Justification::centred, 1);
    g.endTransparencyLayer();
}

// ---- Keyboard and screen-reader access to the tab strip ----

const char* BottomDockComponent::nameForTab(Tab tab) noexcept {
    switch (tab) {
    case Tab::Mixer:
        return "Mixer";
    case Tab::MidiRemote:
        return "Controllers";
    case Tab::Canvas:
        return "Canvas";
    case Tab::Timeline:
        break;
    }
    return "Timeline";
}

juce::String BottomDockComponent::swapTitleForTab(Tab tab) {
    return juce::String("Show ") + nameForTab(tab) + " in the main area";
}

BottomDockComponent::TabAccessibility BottomDockComponent::describeTab(Tab tab, Tab activeTab, bool canvasAway) {
    return {nameForTab(tab), juce::AccessibilityRole::radioButton, tab == activeTab, swapTitleForTab(tab),
            detachTitleForTab(tab, canvasAway)};
}

synth::ui::IconButton& BottomDockComponent::getSwapIcon(Tab tab) noexcept { return buttonForTab(tab).getSwapIcon(); }

// The icon is a plain button, never a Tab stop of its own (the strip is the one stop), named like its tooltip so a
// screen reader reads "Show Mixer in the main area" for the button inside the Mixer tab. A tab whose view is open
// in its own window cannot go to the main area (setMainView refuses it), so its icon is disabled and the tooltip
// says why; such a tab is not in the strip at all while its window is open, so this is what a redock starts from.
void BottomDockComponent::refreshSwapIcons() {
    static const auto pressKey = ShortcutManager::keyPressToDisplayString(
        juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0));
    for (Tab t : tabModel_.getOrder()) {
        auto& icon = getSwapIcon(t);
        const bool inOwnWindow = isViewInOwnWindow(t);
        const juce::String title = describeTab(t, activeTab_).swapTitle;
        icon.setEnabled(!inOwnWindow);
        icon.setTitle(title);
        const auto boundKey = shortcutTextFor(swapActionIdForTab(t));
        icon.setTooltip(inOwnWindow
                            ? juce::String(nameForTab(t)) + " is open in its own window"
                            : formatShortcutHint(title, boundKey.isEmpty() ? pressKey : pressKey + " or " + boundKey));
    }
}

void BottomDockComponent::setShortcutTextSource(std::function<juce::String(const juce::String&)> source) {
    shortcutTextSource_ = std::move(source);
    refreshSwapIcons();
}

// Hides the icon row of the tab being dragged: its slot shows the dashed marker, which a child would paint over.
void BottomDockComponent::setLiftedTab(std::optional<Tab> tab) {
    liftedTab_ = tab;
    for (Tab t : tabModel_.getOrder())
        buttonForTab(t).setIconRowShown(!tab.has_value() || *tab != t);
}

std::unique_ptr<juce::AccessibilityHandler> BottomDockComponent::DockTabButton::createAccessibilityHandler() {
    return std::make_unique<DockTabHandler>(
        *this, [this] { return describeTab(tab_, owner_.activeTab_, owner_.isCanvasAway()); });
}

BottomDockComponent::TabStripFocus::TabStripFocus(BottomDockComponent& owner)
    : owner_(owner) {
    setWantsKeyboardFocus(true);
    setInterceptsMouseClicks(false, false);
    setTitle("Panel tabs");
}

// Role group with the selected tab as its value, so focus landing on the strip reads "Panel tabs,
// Mixer"; the tabs themselves are child elements.
std::unique_ptr<juce::AccessibilityHandler> BottomDockComponent::TabStripFocus::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::group, juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{std::make_unique<ReadOnlyTextValue>(
            [this] { return juce::String(owner_.hasAnyVisibleTab() ? nameForTab(owner_.activeTab_) : ""); })});
}

juce::Component* BottomDockComponent::getActivePanelRoot() noexcept {
    if (!isTabOfferedInStrip(activeTab_))
        return nullptr;
    switch (activeTab_) {
    case Tab::Mixer:
        return mixer_.get();
    case Tab::MidiRemote:
        return &midiRemotePanel_;
    case Tab::Canvas:
        return nullptr; // no canvas panel lives in the dock yet
    case Tab::Timeline:
        break;
    }
    return &timelinePanel_;
}

// Plain Left/Right/Home/End walk the tabs that are offered, in the user's tab order, and stop at the
// ends (tabStripKeyTarget); Return hands focus to the selected tab's panel root, and Down does the same
// then takes the panel's own first Down step (on the Timeline: "Add Track"), since the panel sits below
// the strip. Everything else (the Cmd+digit tab keys included) is left for the app-wide shortcuts.
bool BottomDockComponent::handleTabStripKey(const juce::KeyPress& key) {
    if (key == juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0))
        return pressActiveSwapIcon();
    if (key == juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::altModifier, 0))
        return pressActiveDetachIcon();
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    std::vector<Tab> offered; // the tabs the arrows can select: the Canvas tab is skipped while its window is open
    for (Tab t : offeredTabs())
        if (isTabSelectable(t))
            offered.push_back(t);
    if (offered.empty())
        return false;
    const int current = (int)(std::find(offered.begin(), offered.end(), activeTab_) - offered.begin());

    if (const auto target = tabStripKeyTarget(key, current, (int)offered.size())) {
        selectTabAt(*target);
        return true;
    }
    const bool down = key.isKeyCode(juce::KeyPress::downKey);
    if (!down && !key.isKeyCode(juce::KeyPress::returnKey))
        return false;
    if (auto* panel = getActivePanelRoot()) {
        if (panelFocusHook_)
            panelFocusHook_(*panel);
        else
            panel->grabKeyboardFocus();
        if (down)
            if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
                focused->keyPressed(key);
    }
    return true;
}

void BottomDockComponent::selectTabAt(int offeredIndex) {
    int index = 0;
    for (Tab t : tabModel_.getOrder()) {
        if (!isTabSelectable(t))
            continue;
        if (index++ == offeredIndex) {
            setActiveTab(t);
            return;
        }
    }
}

// Shift+Return: the strip is the one Tab stop, so the active tab's swap icon is pressed from here. Consumed
// whenever a tab is offered, even if the icon is disabled, so the key never falls through to a shortcut.
bool BottomDockComponent::pressActiveSwapIcon() {
    if (!isTabOfferedInStrip(activeTab_))
        return false;
    auto& icon = getSwapIcon(activeTab_);
    if (icon.isEnabled() && icon.onClick)
        icon.onClick(); // not triggerClick(), which posts the click for later
    return true;
}

// Option+Return: the same for the active tab's detach icon. The Canvas tab has none, and the key is still consumed.
bool BottomDockComponent::pressActiveDetachIcon() {
    if (!isTabOfferedInStrip(activeTab_))
        return false;
    if (auto* icon = getDetachIcon(activeTab_); icon != nullptr && icon->isEnabled() && icon->onClick)
        icon->onClick();
    return true;
}

// An icon shows the keyboard focus ring while its modifier is held on the focused strip: that is when Return
// presses it (Shift: swap, Option: detach).
void BottomDockComponent::paintIconFocusRing(juce::Graphics& g) {
    if (!synth::ui::showsFocusRing(stripFocus_) || !isTabOfferedInStrip(activeTab_) || liftedTab_.has_value())
        return;
    const auto modifiers = juce::ModifierKeys::currentModifiers;
    const juce::Component* icon = nullptr;
    if (modifiers.isShiftDown())
        icon = &getSwapIcon(activeTab_);
    else if (modifiers.isAltDown())
        icon = getDetachIcon(activeTab_);
    if (icon == nullptr)
        return;
    synth::ui::paintFocusRingAlways(g, getLocalArea(icon, icon->getLocalBounds()).toFloat(), stripFocus_,
                                    synth::theme::themeOf(*this).metrics.cornerRadiusSmall);
}

void BottomDockComponent::paintTabFocusRing(juce::Graphics& g) {
    if (!isTabOfferedInStrip(activeTab_) || liftedTab_.has_value())
        return;
    if (!synth::ui::showsFocusRing(stripFocus_))
        return;
    // The ring sits on the tab's edge on all four sides, full height, with the tab's own rounded shape (the theme's
    // pill radius, what the look-and-feel draws the tab with), and a band of the strip's background colour keeps it
    // clear of the accent fill inside it, so it reads on the active tab. The band is a stroke concentric to the ring,
    // so it is even all round and the fill's corners are not left outside it. Both lie in the tab's content inset, so
    // the label and icons are never touched, and inside the tab's own bounds, so the repaint a tab switch makes on the
    // old and new tab buttons also clears and draws the whole ring.
    const auto& theme = synth::theme::themeOf(*this);
    const auto outer = buttonForTab(activeTab_).getBounds().toFloat();
    const float thickness = synth::ui::focusRingThickness(theme);
    const float ringRadius = theme.metrics.pillRadius;
    stripFocus_.getProperties().set(synth::ui::kFocusRingAreaProperty, buttonForTab(activeTab_).getBounds().toString());
    // The ring's stroke is centred thickness / 2 inside the edge, the band's centre-line thickness + gap / 2 inside it:
    // the same centre for both curves, so the band's radius is the ring's less the distance between the centre-lines.
    const float bandRadius = juce::jmax(0.0f, ringRadius - (thickness + kFocusFillGap * 0.5f - thickness * 0.5f));
    g.setColour(theme.colors.bg0);
    g.drawRoundedRectangle(outer.reduced(thickness + kFocusFillGap * 0.5f), bandRadius, kFocusFillGap);
    synth::ui::paintFocusRingForTheme(g, theme, outer, ringRadius);
}

} // namespace synth::ui
