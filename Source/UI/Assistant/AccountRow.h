#pragma once

#include "AI/AccountService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

class SignInDialog;
class SpinnerDot;

/**
 * @class AccountRow
 * @brief Slim account-status row shown in the AI panel: "Sign in" when signed out, a greyed
 *        "Signing in..." label while a device-code flow is running, or the signed-in email (or
 *        "Signed in" if the /me fetch failed) plus "Sign out" once authenticated.
 *
 * Driven entirely by setAccountService(). With none attached — the default for every panel/test
 * that hasn't opted into accounts — the row stays invisible (zero preferred height) and does
 * nothing, so it can be added unconditionally to AIChatComponent's layout with no behavior
 * change for callers that never call setAccountService().
 *
 * Ownership note: this class deliberately does NOT subscribe to AccountService's
 * state / access-token listeners itself; AIChatComponent subscribes once (see
 * AIChatComponent::setAccountService()) and calls refresh(), the one entry point a caller
 * uses to tell this row (and any currently-open SignInDialog launched from it) that the snapshot
 * changed.
 */
class AccountRow : public juce::Component {
public:
    AccountRow();
    ~AccountRow() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    // A theme switch recolours the status text, which is set rather than read at each paint.
    void lookAndFeelChanged() override { refreshColours(); }

    // Non-owning, nullable. Pass nullptr to detach — the row goes invisible again.
    void setAccountService(AccountService* service);

    // Re-reads accountService->getSnapshot() and updates this row's UI, then forwards the same
    // notification to a currently-open SignInDialog (if this row launched one and it's still
    // open). Called by AIChatComponent from the AccountService state listener it registers.
    void refresh();

    // What the row's Sign in button does: starts the device sign-in and opens its dialog. The title bar's usage pill
    // (signed out) runs it too, so both ask the same way. Nothing without a service.
    void startSignIn();

    // 0 when no AccountService is attached (row invisible, contributes nothing to layout);
    // a small fixed height otherwise. AIChatComponent::resized() uses this to reserve space
    // above the model-picker row only when the account UI is actually active.
    int getPreferredHeight() const { return accountService != nullptr ? 28 : 0; }

private:
    void updateFromSnapshot(const AccountSnapshot& snapshot);
    void launchSignInDialog();
    void refreshColours();

    AccountService* accountService = nullptr;

    juce::TextButton signInButton;
    juce::TextButton signOutButton;
    juce::Label statusLabel; // email / "Signed in" / "Signing in..."

    // The row fades in and out as a whole, and its three states cross-fade into each other (160 ms in,
    // 110 ms out); layout follows the state that is shown, so a leaving control keeps its place.
    synth::ui::FadeVisibility rowFade_{this};
    synth::ui::FadeVisibility signInFade_{&signInButton};
    synth::ui::FadeVisibility signOutFade_{&signOutButton};
    synth::ui::FadeVisibility statusFade_{&statusLabel};
    // The busy dot beside "Signing in...": the pane's one busy indicator (AIChatComponent/SpinnerDot.h).
    std::unique_ptr<SpinnerDot> signingDot_;
    std::unique_ptr<synth::ui::FadeVisibility> signingDotFade_;
    juce::VBlankAnimatorUpdater vblank_{this};

    // Non-owning; auto-nulls when the dialog (owned by its DialogWindow) is destroyed, whether
    // that happens via its own Cancel button, an auto-close on success, or the native title bar
    // — none of which route back through this class, so a raw pointer would dangle.
    juce::Component::SafePointer<SignInDialog> openDialog;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AccountRow)
};

} // namespace synth
