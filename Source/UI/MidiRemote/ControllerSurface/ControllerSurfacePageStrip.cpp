// ControllerSurfacePageStrip.cpp: see the header. Reuses juce::TextButton exactly like
// every other row in this panel (ControllerSurfaceToolbar's own buttons); the only bespoke bit is
// PageButton's right-click forward, since a plain juce::TextButton has no "distinguish a right-
// click from onClick" hook of its own -- juce::Button::internalClickCallback fires onClick for
// every mouse button a juce::Button was set up to respond to, and setTriggeredOnMouseDown-style
// flags only change WHEN the click fires, never which button triggered it.

#include "UI/MidiRemote/ControllerSurface/ControllerSurfacePageStrip.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/FadeVisibility.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kModeGap = 14; // between the switch and "Yours"
constexpr int kYoursWidth = 34;
} // namespace

namespace test_hooks {
// Mirrors ControllersListComponent.cpp's own hook (same reason: a real
// juce::PopupMenu::showMenuAsync() segfaults on a headless Linux CI runner with no display).
std::function<void(juce::PopupMenu&)>& pageStripContextMenuHookForTest() {
    static std::function<void(juce::PopupMenu&)> hook;
    return hook;
}
} // namespace test_hooks

class ControllerSurfacePageStrip::PageButton : public juce::TextButton {
public:
    explicit PageButton(int page)
        : juce::TextButton(juce::String(page))
        , page_(page) {
        setComponentID("pageButton" + juce::String(page));
        setTitle("Page " + juce::String(page)); // accessible name (Source/UI/CLAUDE.md's accessibility rule)
        setTooltip("Show mapping page " + juce::String(page) + " (right-click to delete it)");
        setClickingTogglesState(false); // the strip drives the "on" state itself -- see setActive()
    }

    int getPage() const noexcept { return page_; }
    // A live theme switch: the accent is copied onto the button, so copy the new one.
    void lookAndFeelChanged() override {
        juce::TextButton::lookAndFeelChanged();
        setActive(getToggleState());
    }

    // The active page gets the theme's accent colour, same token every other selected-state paint
    // in this panel reads (ControllerSurfaceCell.cpp, ControllersListComponent.cpp) -- never a
    // hard-coded colour that would ignore a user's theme override.
    void setActive(bool active) {
        setToggleState(active, juce::dontSendNotification);
        const juce::Colour accent = synth::theme::themeOf(*this).colors.accent;
        setColour(juce::TextButton::buttonOnColourId, accent);
    }

    std::function<void(int page)> onRightClick;

private:
    void mouseDown(const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu()) {
            if (onRightClick)
                onRightClick(page_);
            return; // never starts a left-click-shaped press/click cycle for a right-click
        }
        juce::TextButton::mouseDown(event);
    }

    int page_ = 1;
};

ControllerSurfacePageStrip::ControllerSurfacePageStrip()
    : modeSwitch_(std::make_unique<CardSegmentedSwitch>("Mode", juce::StringArray{"Mixer", "Control"})) {
    addButton_.setButtonText("+");
    addButton_.setComponentID("addPageButton");
    addButton_.setTitle("Add page");
    addButton_.setTooltip("Add a mapping page");
    addButton_.onClick = [this] {
        if (onAddPageRequested)
            onAddPageRequested();
    };
    modeSwitch_->setComponentID("controllerModeSwitch");
    modeSwitch_->setTooltip("What the controls do by themselves. It follows the mode chosen on the device.");
    modeSwitch_->setUpDownSelects(false);
    modeSwitch_->setGlidesSelection(true);
    modeSwitch_->onChange = [this](int index) {
        if (onModeSelected)
            onModeSelected(index);
    };
    yoursLabel_.setComponentID("yourPagesLabel");
    yoursLabel_.setText("Yours", juce::dontSendNotification);
    yoursLabel_.setFont(juce::Font(juce::FontOptions(11.0f)));
    yoursLabel_.setBorderSize({});
    yoursLabel_.setTooltip("Your own mapping pages");
    addChildComponent(*modeSwitch_);
    addChildComponent(yoursLabel_);
    addAndMakeVisible(addButton_);
    rebuildButtons();
}

ControllerSurfacePageStrip::~ControllerSurfacePageStrip() = default;

void ControllerSurfacePageStrip::setPages(int effectivePageCount, int activePage) {
    effectivePageCount = juce::jmax(1, effectivePageCount);
    activePage = juce::jlimit(1, effectivePageCount, activePage);
    if (effectivePageCount == effectivePageCount_ && activePage == activePage_)
        return;

    const bool countChanged = effectivePageCount != effectivePageCount_;
    effectivePageCount_ = effectivePageCount;
    activePage_ = activePage;

    if (countChanged) {
        rebuildButtons();
    } else {
        for (auto* button : pageButtons_)
            button->setActive(button->getPage() == activePage_);
    }
    resized();
}

void ControllerSurfacePageStrip::setMode(int index) {
    if (index < 0)
        modeSwitch_->clearSelection();
    else
        modeSwitch_->setSelectedIndex(index, juce::dontSendNotification);
}

// The switch fades in while the pages slide right to make its room, and back; under Reduce Motion the pages are
// already in place and only the fade runs.
void ControllerSurfacePageStrip::setModesShown(bool shown, bool animate) {
    if (shown == modesShown_ && (animate || !modesFade_.isRunning()))
        return;
    modesShown_ = shown;
    const float to = shown ? 1.0f : 0.0f;
    const double ms = motionMs(FadeVisibility::kFadeInMs, FadeVisibility::kReducedMs);
    if (!animate || !isShowing() || ms <= 0.0) {
        modesFade_.stop();
        revealModes(to);
        return;
    }
    const float from = modesReveal_;
    modesFade_.start(
        vblank_, ms, easeOutCubic, [this, from, to](float t) { revealModes(from + t * (to - from)); },
        [this, to] { revealModes(to); });
}

void ControllerSurfacePageStrip::revealModes(float amount) {
    modesReveal_ = amount;
    for (juce::Component* part :
         {static_cast<juce::Component*>(modeSwitch_.get()), static_cast<juce::Component*>(&yoursLabel_)}) {
        part->setVisible(amount > 0.0f);
        part->setAlpha(amount);
    }
    resized();
}

// The switch leaves Up and Down to its parents; Down means "to the controls this mode runs", not the next button.
bool ControllerSurfacePageStrip::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress(juce::KeyPress::downKey) || !modeSwitch_->hasKeyboardFocus(true) || !onStepToControls)
        return false;
    onStepToControls();
    return true;
}

void ControllerSurfacePageStrip::rebuildButtons() {
    pageButtons_.clear();
    for (int page = 1; page <= effectivePageCount_; ++page) {
        auto* button = pageButtons_.add(new PageButton(page));
        button->setActive(page == activePage_);
        button->onClick = [this, page] {
            if (page != activePage_ && onPageSelected)
                onPageSelected(page);
        };
        button->onRightClick = [this](int page_) { showDeletePageMenu(page_); };
        addAndMakeVisible(button);
    }
    addButton_.toFront(false);
}

void ControllerSurfacePageStrip::showDeletePageMenu(int page) {
    if (page <= 1) // page 1 always exists -- nothing to offer
        return;
    auto menu = juce::PopupMenu();
    synth::ui::addDestructiveItem(menu, "Delete page", [this, page] {
        if (onDeletePageRequested)
            onDeletePageRequested(page);
    });
    if (auto& hook = test_hooks::pageStripContextMenuHookForTest())
        hook(menu);
    else
        menu.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
}

juce::Button* ControllerSurfacePageStrip::getPageButtonForTest(int page) const {
    for (auto* button : pageButtons_)
        if (button->getPage() == page)
            return button;
    return nullptr;
}

void ControllerSurfacePageStrip::resized() {
    auto bounds = getLocalBounds().reduced(0, (getHeight() - kButtonSize) / 2);
    const int modesWidth = kModeSwitchWidth + kModeGap + kYoursWidth;
    auto modes = bounds.withWidth(modesWidth);
    modeSwitch_->setBounds(
        modes.removeFromLeft(kModeSwitchWidth).withSizeKeepingCentre(kModeSwitchWidth, kModeSwitchHeight));
    yoursLabel_.setBounds(modes.withTrimmedLeft(kModeGap));
    const float aside = prefersReducedMotion() ? (modesShown_ ? 1.0f : 0.0f) : modesReveal_;
    bounds.removeFromLeft(juce::roundToInt((float)modesWidth * aside));
    for (auto* button : pageButtons_) {
        button->setBounds(bounds.removeFromLeft(kButtonSize));
        bounds.removeFromLeft(kGap);
    }
    addButton_.setBounds(bounds.removeFromLeft(kButtonSize));
}

void ControllerSurfacePageStrip::paint(juce::Graphics& g) {
    yoursLabel_.setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    g.fillAll(lf != nullptr ? lf->getTheme().colors.surface : juce::Colours::black);
}

} // namespace synth::ui
