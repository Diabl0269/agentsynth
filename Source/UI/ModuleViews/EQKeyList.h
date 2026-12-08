// EQKeyList.h -- the popover behind the EQ window's "All keys" link: every mouse gesture and key of the curve, in two
// sections, grown out of the link.
#pragma once

#include "EQHints.h"
#include "UI/Layout/PopoverContent.h"

namespace synth::ui {

class EQKeyList
    : public juce::Component
    , public PopoverContent {
public:
    explicit EQKeyList(const ShortcutManager* shortcuts);

    bool growsFromOpener() const override { return true; }
    void paint(juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    const std::vector<EqKeySection>& getSections() const noexcept { return sections_; }

private:
    std::vector<EqKeySection> sections_; // rows with no key are already left out
};

} // namespace synth::ui
