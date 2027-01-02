// AllEqsWindow.cpp -- its remembered place and its close.
#include "AllEqsWindow.h"
#include "MainWindowPlacement.h"
#include "UI/Layout/DetachablePanelHost/DetachedPanelWindow.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

AllEqsWindow::AllEqsWindow(EqTrackListHost& list, juce::ApplicationProperties* settings, juce::Component& centreOn,
                           bool onDesktop)
    : juce::DialogWindow(kTitle, juce::Colours::darkgrey, /*escapeKeyTriggersCloseButton*/ false, onDesktop)
    , settings_(settings)
    , returnFocus_(juce::Component::getCurrentlyFocusedComponent())
    , shell_(new AllEqsShell(list, settings != nullptr ? settings->getUserSettings() : nullptr)) {
    // The app's own look, never the default one: in the plugin the default belongs to the host.
    setLookAndFeel(&centreOn.getLookAndFeel());
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setContentOwned(shell_, /*resizeToFit*/ true); // last: the drawn frame would be added to its size
    setResizeLimits(AllEqsShell::kMinWidth, AllEqsShell::kMinHeight, 4000, 4000);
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
    if (onClosing)
        onClosing();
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
    const bool hadKeys = hasKeyboardFocus(true); // not when the user went on in another window
    setVisible(false);
    if (hadKeys && returnFocus_ != nullptr && returnFocus_->isShowing())
        returnFocus_->grabKeyboardFocus();
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<AllEqsWindow>(this)] { delete safe.getComponent(); });
}

} // namespace synth::ui
