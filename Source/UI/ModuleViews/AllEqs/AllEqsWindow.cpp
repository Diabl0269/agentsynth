// AllEqsWindow.cpp -- the shell's layout, its remembered place and its close.
#include "AllEqsWindow.h"
#include "MainWindowPlacement.h"
#include "UI/Layout/DetachablePanelHost/DetachedPanelWindow.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/ModuleViews/EQWindow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

AllEqsShell::AllEqsShell() { setSize(kWidth, kHeight); }

AllEqsShell::~AllEqsShell() { setBody(nullptr, nullptr); }

void AllEqsShell::setBody(std::unique_ptr<EQWindow> body, juce::AudioProcessorGraph::Node::Ptr node) {
    body_.reset();
    node_ = std::move(node);
    body_ = std::move(body);
    if (body_ == nullptr)
        return;
    addAndMakeVisible(*body_);
    resized();
}

// The body fills the window for now. A toolbar takes its strip off the top, the EQ list its column off the left and
// the line above the curve its row, in that order, before the body gets the rest.
void AllEqsShell::resized() {
    const auto area = getLocalBounds();
    if (body_ != nullptr)
        body_->setBounds(area);
}

AllEqsWindow::AllEqsWindow(juce::ApplicationProperties* settings, juce::Component& centreOn, bool onDesktop)
    : juce::DialogWindow(kTitle, juce::Colours::darkgrey, /*escapeKeyTriggersCloseButton*/ false, onDesktop)
    , settings_(settings)
    , shell_(new AllEqsShell()) {
    // The app's own look, never the default one: in the plugin the default belongs to the host.
    setLookAndFeel(&centreOn.getLookAndFeel());
    setContentOwned(shell_, /*resizeToFit*/ true);
    setResizable(true, false);
    setUsingNativeTitleBar(true);
    setResizeLimits(EQWindow::kMinWidth, EQWindow::kMinHeight, 4000, 4000);
    placeOn(centreOn);
}

AllEqsWindow::~AllEqsWindow() {
    if (settings_ != nullptr && settings_->getUserSettings() != nullptr) {
        settings_->getUserSettings()->setValue(kBoundsKey, getBounds().toString());
        settings_->getUserSettings()->saveIfNeeded();
    }
    clearContentComponent(); // the body goes while the window around it is still whole
    setLookAndFeel(nullptr);
}

void AllEqsWindow::placeOn(juce::Component& centreOn) {
    const auto* saved = settings_ != nullptr ? settings_->getUserSettings() : nullptr;
    const auto bounds =
        saved != nullptr ? juce::Rectangle<int>::fromString(saved->getValue(kBoundsKey)) : juce::Rectangle<int>();
    if (isPlausibleRestoredBounds(bounds))
        setBounds(bounds);
    else if (synth::hasMainDisplay())
        centreAroundComponent(&centreOn, getWidth(), getHeight());
}

void AllEqsWindow::lookAndFeelChanged() {
    juce::DialogWindow::lookAndFeelChanged();
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        setBackgroundColour(synth::theme::windowBackgroundFor(lf->getTheme()));
}

bool AllEqsWindow::keyPressed(const juce::KeyPress& key) {
    return (onAppShortcut && onAppShortcut(key)) || juce::DialogWindow::keyPressed(key);
}

bool AllEqsWindow::isClosing() const { return closing_ || PopupMotion::isDismissing(*this); }

// The title bar's button fades the window out first; a close that already faded it (closeHostingWindow calls this from
// its fade's end) hides it at once.
void AllEqsWindow::closeButtonPressed() {
    if (PopupMotion::isDismissing(*this)) {
        finishClose();
        return;
    }
    PopupMotion::dismiss(*this, [safe = juce::Component::SafePointer<AllEqsWindow>(this)] {
        if (safe != nullptr)
            safe->finishClose();
    });
}

// Deleting now would pull the window out from under the key or click handler that is closing it.
void AllEqsWindow::finishClose() {
    if (closing_)
        return;
    closing_ = true;
    setVisible(false);
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<AllEqsWindow>(this)] { delete safe.getComponent(); });
}

} // namespace synth::ui
