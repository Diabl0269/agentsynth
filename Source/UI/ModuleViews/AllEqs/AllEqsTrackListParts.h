// AllEqsTrackListParts.h -- the EQ list's one Tab stop, shared by its two units.
#pragma once

#include "AllEqsTrackList.h"
#include "UI/Layout/KeyedRows.h"

namespace synth::ui {

class AllEqsTrackList::Rows : public juce::Component {
public:
    explicit Rows(AllEqsTrackList& list);

    std::function<void()> onResized;

    bool keyPressed(const juce::KeyPress& key) override { return list_.rowKeyPressed(key); }
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType) override { list_.showCursor(); }
    void resized() override {
        if (onResized)
            onResized();
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::list);
    }

private:
    AllEqsTrackList& list_;
};

} // namespace synth::ui
