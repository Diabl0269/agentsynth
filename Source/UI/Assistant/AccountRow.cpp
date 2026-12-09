#include "AccountRow.h"
#include "AIChatComponent/SpinnerDot.h"
#include "SignInDialog.h"

namespace synth {

AccountRow::AccountRow() {
    // Ids so test mode can read the signed-in state (docs/development/test-mode.md#test-account).
    signInButton.setComponentID("accountSignIn");
    signOutButton.setComponentID("accountSignOut");
    statusLabel.setComponentID("accountStatus");
    addChildComponent(signInButton);
    signInButton.setButtonText("Sign in");
    signInButton.setTooltip("Sign in to your account");
    signInButton.onClick = [this] { startSignIn(); };

    addChildComponent(signOutButton);
    signOutButton.setButtonText("Sign out");
    signOutButton.setTooltip("Sign out");
    signOutButton.onClick = [this] {
        if (accountService != nullptr)
            accountService->signOut();
    };

    addChildComponent(statusLabel);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    statusLabel.setMinimumHorizontalScale(1.0f);
    signingDot_ = std::make_unique<SpinnerDot>();
    signingDotFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{signingDot_.get()});
    addChildComponent(*signingDot_);
    signingDot_->setSize(8, 8);
    signingDot_->setAccessible(false); // decorative: the label beside it says "Signing in..."
    signingDot_->setInterceptsMouseClicks(false, false);
    signingDot_->setComponentID("accountSigningDot");
    signingDotFade_->onFrame = [this] { resized(); };
    signingDotFade_->onHidden = [this] { signingDot_->stopPulse(vblank_); };

    // Invisible/zero-height until setAccountService() attaches a real service — this is the
    // default state for every existing caller that doesn't know about accounts yet.
    setVisible(false);
}

AccountRow::~AccountRow() { signingDot_->stopPulse(vblank_); }

void AccountRow::setAccountService(AccountService* service) {
    accountService = service;

    if (accountService == nullptr) {
        rowFade_.setShown(false);
        return;
    }

    // Synchronous, not routed through the state listeners — AIChatComponent subscribes and
    // calls refresh(), and the caller needs an immediately-truthful reflection of the
    // snapshot right after attaching, not one that depends on a later dispatch-loop pump. The
    // controls take their state while the row is still hidden, so only the row itself fades in.
    updateFromSnapshot(accountService->getSnapshot());
    rowFade_.setShown(true);
}

void AccountRow::refresh() {
    if (accountService == nullptr)
        return;

    const auto snapshot = accountService->getSnapshot();
    updateFromSnapshot(snapshot);

    if (auto* dialog = openDialog.getComponent())
        dialog->refresh();
}

void AccountRow::refreshColours() {
    if (accountService != nullptr)
        updateFromSnapshot(accountService->getSnapshot());
}

void AccountRow::updateFromSnapshot(const AccountSnapshot& snapshot) {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    const juce::Colour normalText = lf != nullptr ? lf->getTheme().colors.textPrimary : juce::Colours::white;
    const juce::Colour mutedText = lf != nullptr ? lf->getTheme().colors.textMuted : juce::Colours::grey;

    const bool signingIn = snapshot.state == AccountState::SigningIn;
    signingDotFade_->setShown(signingIn);
    if (signingIn)
        signingDot_->startPulse(vblank_);
    else if (!signingDotFade_->isFading())
        signingDot_->stopPulse(vblank_);

    switch (snapshot.state) {
    case AccountState::SignedOut:
        signInFade_.setShown(true);
        signOutFade_.setShown(false);
        statusFade_.setShown(false);
        break;

    case AccountState::SigningIn:
        statusLabel.setColour(juce::Label::textColourId, mutedText);
        statusLabel.setText("Signing in...", juce::dontSendNotification);
        signInFade_.setShown(false);
        signOutFade_.setShown(false);
        statusFade_.setShown(true);
        break;

    case AccountState::SignedIn:
        statusLabel.setColour(juce::Label::textColourId, normalText);
        statusLabel.setText(snapshot.email.isNotEmpty() ? snapshot.email : juce::String("Signed in"),
                            juce::dontSendNotification);
        signInFade_.setShown(false);
        signOutFade_.setShown(true);
        statusFade_.setShown(true);
        break;
    }

    resized();
}

void AccountRow::startSignIn() {
    if (accountService == nullptr)
        return;
    accountService->beginSignIn();
    launchSignInDialog();
}

void AccountRow::launchSignInDialog() {
    if (accountService != nullptr)
        openDialog = synth::launchSignInDialog(*accountService, *this);
}

void AccountRow::paint(juce::Graphics&) {
    // No background of its own — sits directly on AIChatComponent's already-painted panel.
}

void AccountRow::resized() {
    auto b = getLocalBounds();

    // Right-aligned to match signOutButton below and AIChatComponent's upsellButton in the row
    // beneath this one — every bottom-chrome action button hugs the same edge so the stack reads
    // as one coherent column instead of alternating sides.
    if (signInFade_.isShown()) {
        signInButton.setBounds(b.removeFromRight(90));
        return;
    }

    if (signOutFade_.isShown())
        signOutButton.setBounds(b.removeFromRight(90).reduced(2, 2));

    if (signingDot_->isVisible()) { // covers the fade-out too
        const int indent = juce::roundToInt(14.0f * signingDotFade_->progress());
        signingDot_->setTopLeftPosition(0, b.getCentreY() - signingDot_->getHeight() / 2);
        b.removeFromLeft(indent);
    }
    statusLabel.setBounds(b);
}

} // namespace synth
