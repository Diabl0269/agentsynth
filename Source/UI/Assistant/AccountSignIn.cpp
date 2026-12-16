#include "AccountSignIn.h"
#include "SignInDialog.h"

namespace synth {

void AccountSignIn::start(juce::Component& centreAround) {
    if (service_ == nullptr)
        return;
    service_->beginSignIn();
    openDialog_ = synth::launchSignInDialog(*service_, centreAround);
}

void AccountSignIn::refresh() {
    if (auto* dialog = openDialog_.getComponent())
        dialog->refresh();
}

} // namespace synth
