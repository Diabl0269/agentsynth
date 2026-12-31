// EqClashCount.h -- the count on a row of the EQ list: in how many places of the song that track clashes with the
// edited EQ's (docs/layout/visualizers.md#scanning-the-whole-song).
#pragma once

#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** A press shows the places. The owner fades it: with nothing to count it keeps drawing its last number. A Tab stop
 *  only while the owner says so; Return presses it. */
class EqClashCount : public juce::Button {
public:
    struct Look {
        juce::String track, edited; // the names in its words
        int count = 0;
        bool stale = false; // the song changed since: dashed and quiet, never filled
        bool operator==(const Look&) const = default;
    };

    EqClashCount();
    void setLook(const Look& look, bool animate);
    const Look& getLook() const noexcept { return look_; }
    /** Its places are on show. */
    void setOpen(bool open);
    bool isOpen() const noexcept { return open_.isShown(); }
    /** The drawn pill, centred in this. */
    juce::Rectangle<int> pill() const;

    /** The keys of the list it is in, offered before a scrolling parent takes them; true when used. */
    std::function<bool(const juce::KeyPress&)> onListKey;
    bool keyPressed(const juce::KeyPress& key) override;
    using juce::Button::keyPressed;
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

    static constexpr int kHeight = 17;
    static constexpr int kRingRoom = 2; // around the pill, for the focus ring
    static constexpr int kMinWidth = 22;

private:
    Look look_;
    juce::String leavingText_;
    KeyedPointTween number_{*this}; // x: how far the cross-fade to the number has run
    FadeAmount stale_{*this};
    FadeAmount open_{*this};
};

} // namespace synth::ui
