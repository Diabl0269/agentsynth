// EqScanResultLine.h -- what a whole-song scan found, at the foot of the EQ list
// (docs/layout/visualizers.md#scanning-the-whole-song).
#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** One line, and a second quieter one for a note. It fades in and out with its height (at once under Reduce Motion),
 *  and new words cross-fade. */
class EqScanResultLine : public juce::Component {
public:
    EqScanResultLine();

    /** Empty `result` takes the line away. */
    void show(const juce::String& result, const juce::String& note, bool animate);
    juce::String getText() const { return shown_.isShown() ? words_.result : juce::String(); }
    juce::String getNote() const { return shown_.isShown() ? words_.note : juce::String(); }
    /** The height to give it now, and a call whenever that has changed. */
    int getEasedHeight() const;
    std::function<void()> onHeightChanged;

    void paint(juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    static constexpr int kLine = 26;
    static constexpr int kNote = 15;

private:
    struct Words {
        juce::String result, note;
        bool operator==(const Words&) const = default;
        int height() const { return kLine + (note.isEmpty() ? 0 : kNote); }
    };
    void paintWords(juce::Graphics& g, const Words& words, float alpha) const;

    Words words_, leaving_;
    KeyedPointTween change_{*this}; // x: how far the cross-fade has run; y: how much taller it is drawn
    FadeVisibility shown_{this};
};

} // namespace synth::ui
