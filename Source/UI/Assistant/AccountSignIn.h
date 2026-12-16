#pragma once

#include "AI/AccountService.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

class SignInDialog;

/**
 * The panel's way into signing in: the title bar's Sign in pill, the notices and the cards all run start(). It starts
 * the device flow, opens its dialog and, through refresh(), tells an open dialog that the account changed (the owner
 * subscribes to the AccountService once and calls it). It draws nothing.
 */
class AccountSignIn {
public:
    // Non-owning, nullable.
    void setAccountService(AccountService* service) { service_ = service; }
    /** Starts the device sign-in and opens its dialog, centred on `centreAround`. Nothing without a service. */
    void start(juce::Component& centreAround);
    /** Forwards an account change to the dialog, when one is open. */
    void refresh();

private:
    AccountService* service_ = nullptr;
    // Non-owning; auto-nulls when the dialog (owned by its DialogWindow) goes, however it was closed.
    juce::Component::SafePointer<SignInDialog> openDialog_;
};

} // namespace synth
