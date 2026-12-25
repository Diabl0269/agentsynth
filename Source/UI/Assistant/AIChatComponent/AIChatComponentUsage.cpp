#include "AI/AccountUsage.h"
#include "AIChatComponent.h"
#include "AIChatTitleBar.h"
#include "UI/Layout/PopupHost.h"
#include "UsageCard.h"

namespace synth {

// Concern: the title bar's usage widget wired to the account. The widget shows one UsageSummary (AI/UsageSummary.h);
// this gives it the account's summary whenever the account changes (including the re-read after every reply or build,
// AIChatComponentSending.cpp and AIChatComponentSong.cpp) and opens what a press leads to: the details card, or the
// sign-in while signed out. How the widget looks is UsageWidget; what the card says is UsageCard.

void AIChatComponent::pushUsageToTitleBar() {
    if (titleBar == nullptr)
        return;
    const auto summary =
        accountServicePtr != nullptr ? usageSummaryOf(accountServicePtr->getSnapshot()) : UsageSummary();
    // The card shows the numbers it was opened with: close it when they change under it, so it never goes stale.
    const bool changed = !(titleBar->usageWidget().summary() == summary);
    titleBar->usageWidget().setSummary(summary);
    if (changed && usageSlot_ != nullptr && usageSlot_->isOpen())
        usageSlot_->close();
}

void AIChatComponent::usageWidgetClicked() {
    auto& widget = titleBar->usageWidget();
    const auto summary = widget.summary();
    if (summary.signedOut) {
        startSignIn();
        return;
    }
    if (!summary.known && !summary.signedIn)
        return;
    if (usageSlot_ == nullptr)
        usageSlot_ = std::make_unique<synth::ui::PopoverSlot>();
    synth::ui::PopoverOptions options;
    options.trigger = &widget;
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    usageSlot_->open(
        [&] {
            return std::make_unique<UsageCard>(
                summary,
                [safeThis] {
                    if (auto* self = safeThis.getComponent()) {
                        self->usageSlot_->close();
                        self->openUpgradePage();
                    }
                },
                [safeThis] {
                    if (auto* self = safeThis.getComponent()) {
                        self->usageSlot_->close();
                        if (self->accountServicePtr != nullptr)
                            self->accountServicePtr->signOut();
                    }
                });
        },
        widget.getScreenBounds(), this, options);
}

} // namespace synth
