// EQComparedNames.h -- the compared tracks' names beside the EQ card's Compare button: a colour dot and a name each, up
// to three, then "+N". Names that come, go or move fade and slide; the owner steps the change.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/** Only the "+N" and a name that was cut short take the mouse (for their tooltip); the rest of the row is the card's.
 */
class EQComparedNames
    : public juce::Component
    , public juce::TooltipClient {
public:
    static constexpr int kMostNames = 3;

    struct Name {
        juce::String id;
        juce::String name;
        juce::Colour colour;
    };
    /** Where one name (or the "+N", which has the empty id) rests, from the left edge. */
    struct Placed {
        juce::String id;
        juce::String text;
        juce::String tip; // empty when the text says it all
        juce::Colour colour;
        float x = 0.0f;
        float width = 0.0f;
        bool operator==(const Placed&) const = default;
    };

    EQComparedNames();

    /** What `room` pixels hold of `names`, in their order: cut alike, and fewer of them, before any is unreadable. */
    static std::vector<Placed> place(const std::vector<Name>& names, int room);

    /** The names to move to; step() takes them there. */
    void aim(std::vector<Placed> wanted);
    /** 0 is where the names were at aim(), 1 where they rest. */
    void step(float progress);

    /** The texts at rest, left to right. */
    juce::StringArray texts() const;

    void paint(juce::Graphics& g) override;
    bool hitTest(int x, int y) override;
    juce::String getTooltip() override;

private:
    struct Item {
        Placed at;
        float fromX = 0.0f, fromAlpha = 0.0f, x = 0.0f, alpha = 0.0f;
        bool leaving = false;
    };
    const Item* itemAt(float x) const;

    std::vector<Item> items_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQComparedNames)
};

} // namespace synth::ui
