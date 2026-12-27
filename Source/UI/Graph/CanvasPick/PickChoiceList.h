#pragma once

// The small list that opens at the pointer when a cable names a module but several of its jacks could take it: a
// heading and one row per jack, those already connected greyed. It lies on the canvas (a child of it, not a window),
// paints on the popovers' ground, and takes the keys while it is open: Up and Down move, Return connects, Escape
// closes it. docs/layout/cables.md#connecting-to-a-whole-module.

#include "UI/Layout/FadeAmount.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

struct PickChoice {
    juce::String name;
    bool connected = false; // greyed, says "Connected", cannot be chosen
};

class PickChoiceList final : public juce::Component {
public:
    static constexpr int kWidth = 176;
    static constexpr int kRowHeight = 26;
    static constexpr int kPad = 4;

    PickChoiceList(const juce::String& header, std::vector<PickChoice> choices);
    ~PickChoiceList() override;

    /** A row was chosen (its index in `choices`). The list is already closing. */
    std::function<void(int)> onPick;

    /** Opens at `at` (`parent`'s space), kept inside `parent`. With `closeOnPressOutside` a press anywhere else closes
     *  it and still lands; without it the owner closes it. */
    void showAt(juce::Component& parent, juce::Point<int> at, bool closeOnPressOutside);
    /** Closes it; it leaves its parent when its fade is over. The owner keeps it alive until isGone(). */
    void dismiss();
    bool isClosing() const noexcept { return closing_; }
    bool isGone() const noexcept { return closing_ && getParentComponent() == nullptr; }

    /** Up, Down, Home, End, Return, Space and Escape; also for keys that reached the owner instead. */
    bool handleKey(const juce::KeyPress& key);
    bool keyPressed(const juce::KeyPress& key) override { return handleKey(key); }

    int rowCount() const noexcept { return (int)rows_.size(); }
    juce::Button& row(int index);
    /** The highlighted row, -1 when none. */
    int highlighted() const noexcept { return highlighted_; }
    juce::String headerText() const { return header_; }

    bool hitTest(int x, int y) override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    class Row;
    void highlight(int index);
    void step(int from, int direction);
    void choose(int index);
    juce::Rectangle<int> panelArea() const;
    void applyFrame();

    juce::String header_;
    std::vector<PickChoice> choices_;
    juce::Viewport viewport_;
    juce::Component holder_;
    std::vector<std::unique_ptr<Row>> rows_;
    int highlighted_ = -1;
    bool closing_ = false;
    bool listening_ = false;
    juce::Component::SafePointer<juce::Component> returnFocus_;
    juce::Image shadow_;
    FadeAmount fade_{*this};
};

} // namespace synth::ui
