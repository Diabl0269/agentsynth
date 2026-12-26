#pragma once

// UsageCard.h -- the card the title bar's usage widget opens: how many uses are left, which plan and when they refill,
// what a song and a reply cost, (Free only) a "Get Pro" link, and under a divider the account's email and Sign out. Its
// words come from UsageSummary, the one reading every usage surface shares. It is popover content (PopupHost.h): it
// grows out of the widget and shrinks back into it.
#include "AI/UsageSummary.h"
#include "UI/Layout/PopoverContent.h"
#include "UI/Layout/TextLinkButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth {

class UsageCard
    : public juce::Component
    , public synth::ui::PopoverContent {
public:
    static constexpr int kWidth = 268;
    static constexpr int kPad = 14;

    /** `onGetPro` runs when the Get Pro link is pressed (Free plans only), `onSignOut` when Sign out is (signed in
     *  only); the popover closes first in both. */
    UsageCard(const UsageSummary& summary, std::function<void()> onGetPro, std::function<void()> onSignOut = {});

    bool growsFromOpener() const override { return true; }
    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    juce::String headlineText() const { return headline_.getText(); }
    juce::String detailText() const { return detail_.getText(); }
    juce::String noteText() const { return note_.getText(); }
    /** The Get Pro link, null on a Pro account. */
    synth::ui::TextLinkButton* getProLink() { return getPro_.get(); }
    /** The Sign out button, null when the summary has no signed-in account. */
    synth::ui::TextLinkButton* signOutButton() { return signOut_.get(); }
    juce::String accountText() const { return account_.getText(); }

private:
    int layoutHeight(bool apply);

    juce::Label headline_;
    juce::Label detail_;
    juce::Label note_;
    std::unique_ptr<synth::ui::TextLinkButton> getPro_;
    juce::Label account_;
    std::unique_ptr<synth::ui::TextLinkButton> signOut_;
    int dividerY_ = -1;
};

} // namespace synth
