// Concern: DetachablePanelHost's dock/detach state machine, header layout, and
// themed icon application.
#include "DetachablePanelHost.h"
#include "DockBackButton.h"

namespace synth::ui {

DetachablePanelHost::DetachablePanelHost(juce::Component& panel, juce::String title, juce::String boundsKey,
                                         juce::ApplicationProperties* appProperties,
                                         synth::theme::AppLookAndFeel* lookAndFeel, ShortcutManager* shortcutManager)
    : panel_(panel)
    , title_(std::move(title))
    , boundsKey_(std::move(boundsKey))
    , appProperties_(appProperties)
    , lookAndFeel_(lookAndFeel)
    , shortcutManager_(shortcutManager)
    , dockBackButton_(std::make_unique<DockBackButton>()) {
    // paint() is intentionally blank -- this host is never itself a click target, only its header
    // strip and panel_ children are. Belt-and-braces against a host left erroneously visible (e.g. a
    // future MixerPlacementController-style bug that force-shows it via addAndMakeVisible() without
    // re-running BottomDockComponent::applyTabVisibility()): clicks now fall through to whatever
    // sibling sits behind it instead of being silently swallowed.
    setInterceptsMouseClicks(false, true);

    titleLabel_.setText(title_, juce::dontSendNotification);
    titleLabel_.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(titleLabel_);

    detachButton_.setClickingTogglesState(false);
    // Button's ctor seeds its text from the component name passed to DrawableButton's ctor
    // ("detachPanel") -- clear it explicitly so an ImageFitted, icon-only button never draws or
    // reports button text (Button::getButtonText() otherwise returns that name verbatim).
    detachButton_.setButtonText({});
    detachButton_.onClick = [this] { toggleDetach(); };
    dockBackButton_->onClick = [this] { setDetached(false); };
    addAndMakeVisible(detachButton_);

    addAndMakeVisible(panel_);

    headerFade_.onFrame = [this] { resized(); };
    applyTooltip();
}

DetachablePanelHost::~DetachablePanelHost() {
    // If still detached when this host itself is torn down (app/plugin-editor shutdown with a
    // panel open in its own window), just drop the window -- panel_ is owned elsewhere (by
    // BottomDockComponent/MainComponent) and outlives us regardless; ~DetachedPanelWindow's own
    // destructor drops its reference to the borrowed panel/button/title before unwinding, so this
    // never touches freed memory either way.
    window_.reset();
}

void DetachablePanelHost::setEmbeddedHeader(bool embedded) {
    if (embeddedHeader_ == embedded)
        return;
    embeddedHeader_ = embedded;
    resized();
    repaint();
}

void DetachablePanelHost::setEditsBlocked(bool blocked, std::function<void()> onRefused) {
    editsBlocked_ = blocked;
    onEditRefused_ = std::move(onRefused);
    if (window_ != nullptr)
        window_->setEditsBlocked(editsBlocked_, onEditRefused_);
}

void DetachablePanelHost::setHostedPanelFocusRegion(juce::String id, juce::Component& root) {
    focusRegionId_ = std::move(id);
    focusRegionRoot_ = &root;
    if (window_ != nullptr)
        window_->registerHostedPanelFocusRegion(focusRegionId_, *focusRegionRoot_);
}

void DetachablePanelHost::setDetached(bool detached) {
    if (detached == isDetached())
        return;

    if (detached) {
        headerFade_.snapTo(headerFade_.isShown()); // no fade runs on the strip while the panel is away
        window_ = std::make_unique<DetachedPanelWindow>(panel_, title_, boundsKey_, appProperties_, lookAndFeel_,
                                                        shortcutManager_);
        window_->onCloseRequested = [this] { setDetached(false); };
        window_->onAppShortcut = onAppShortcutFallback;
        if (auto* slot = dynamic_cast<DockBackSlot*>(&panel_))
            slot->setDockBackButton(dockBackButton_.get());
        if (editsBlocked_)
            window_->setEditsBlocked(true, onEditRefused_);
        if (focusRegionRoot_ != nullptr)
            window_->registerHostedPanelFocusRegion(focusRegionId_, *focusRegionRoot_);
        // Promote the window to a real native peer BEFORE setVisible(true) --
        // setVisible() alone never creates one (see setCreatesNativeWindows()'s doc comment on
        // DetachablePanelHost.h). window_'s bounds are already the restored/centred-default ones
        // from its own constructor's restoreBoundsOrDefault(); TopLevelWindow::addToDesktop() reads
        // the component's CURRENT bounds to size/position the native peer (juce_Component.cpp's
        // addToDesktop() takes getScreenPosition() and never touches the existing size), so those
        // bounds survive the promotion unchanged -- no bounds re-apply needed after this call.
        if (createsNativeWindows_ && hasPrimaryDisplayForNativeWindow())
            addDetachedWindowToDesktop(*window_);
        window_->setVisible(true);
        window_->toFront(true);
    } else {
        // The toolbar gives the button back, then panel_ returns to OUR OWN tree -- addAndMakeVisible
        // auto-detaches a child from whatever parent (the window's Content) currently holds it,
        // same idiom BottomDockComponent's own constructor uses to take timelinePanel_ in.
        if (auto* slot = dynamic_cast<DockBackSlot*>(&panel_))
            slot->setDockBackButton(nullptr);
        addAndMakeVisible(panel_);
        window_.reset();
        headerFade_.snapTo(!embeddedHeader_); // back docked: the strip is as the host wants it, no fade
        resized();
    }

    applyTooltip();
    if (onDetachedStateChanged)
        onDetachedStateChanged();
}

void DetachablePanelHost::resized() {
    if (isDetached())
        return; // nothing docked to lay out -- the window lays out its own borrowed copy

    auto bounds = getLocalBounds();
    headerFade_.setShown(!embeddedHeader_);
    // The strip's room follows its fade, so the panel slides instead of jumping.
    if (const int height = juce::roundToInt((float)kHeaderStripHeight * headerFade_.progress()); height > 0) {
        auto header = bounds.removeFromTop(height);
        detachButton_.setBounds(header.removeFromRight(kHeaderStripHeight));
        titleLabel_.setBounds(header);
    }
    panel_.setBounds(bounds);
}

void DetachablePanelHost::paint(juce::Graphics&) {
    // Intentionally blank -- the header strip is two plain themed child components (a Label + a
    // DrawableButton), not a painted background.
}

void DetachablePanelHost::lookAndFeelChanged() { applyIcon(); }

void DetachablePanelHost::applyIcon() {
    // dynamic_cast<AppLookAndFeel*> with a null fallback -- same headless-safe convention
    // MainComponent::applyToolbarIcons uses, so a test LnF (or none yet, before this Component is
    // added to a parent hierarchy) just leaves the button blank rather than crashing.
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr)
        return;
    auto base = lf->getIcon(synth::theme::Icon::ActionDetachWindow);
    if (base == nullptr)
        return;
    const auto& colors = lf->getTheme().colors;
    auto hoverIcon = base->createCopy();
    hoverIcon->replaceColour(colors.textMuted, colors.textPrimary);
    detachButton_.setImages(base.get(), hoverIcon.get(), hoverIcon.get());
}

void DetachablePanelHost::applyTooltip() {
    // setButtonText({}) above clears getButtonText() (the ButtonAccessibilityHandler
    // fallback getTitle() otherwise uses), so without an explicit title this icon-only button was
    // unnamed to a screen reader both docked AND inside its own DetachedPanelWindow -- same fix as
    // BottomDockComponent::refreshDetachButton()'s own detach button.
    detachButton_.setTooltip("Open in window");
    detachButton_.setTitle("Open in window");
}

} // namespace synth::ui
