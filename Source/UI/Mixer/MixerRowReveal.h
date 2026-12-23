#pragma once

#include "UI/Layout/FadeAmount.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

// MixerRowReveal.h (docs/mixer/edit-on-canvas.md#icons-at-rest): how far each row of an insert or send list has
// brought its icons out, 0 at rest to 1 while the pointer is in the row, the row holds the keyboard row ring, or a
// control of the row holds real focus. It watches the pointer over the list and its controls itself.
namespace synth::ui {

class MixerRowReveal final
    : private juce::MouseListener
    , private juce::FocusChangeListener {
public:
    /** `rowAt` maps a point in `list` to a row, -1 for none. `onFrame` runs on every change of any row's amount. */
    MixerRowReveal(juce::Component& list, std::function<int(juce::Point<int>)> rowAt, std::function<void()> onFrame);
    ~MixerRowReveal() override;

    /** The row holding the panel's row ring, -1 for none. */
    void setFocusedRow(int row);
    /** Forgets every row: call when the list's rows are replaced. */
    void reset();
    /** Lands `row` fully out: a rebuilt list carries on from the one it replaces. */
    void snapShown(int row);
    float amount(int row) const;

private:
    void globalFocusChanged(juce::Component* focused) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void pointerAt(const juce::MouseEvent& e);
    int rowUnder(juce::Point<int> position) const;
    FadeAmount& fadeFor(int row);
    void refresh();

    juce::Component& list_;
    std::function<int(juce::Point<int>)> rowAt_;
    std::function<void()> onFrame_;
    std::vector<std::unique_ptr<FadeAmount>> rows_;
    int pointerRow_ = -1;
    int focusedRow_ = -1;
    int childRow_ = -1;
};

} // namespace synth::ui
