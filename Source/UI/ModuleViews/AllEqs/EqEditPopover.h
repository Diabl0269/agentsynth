// EqEditPopover.h -- the Edit menu of the line above the curve while the list is hidden: one row per EQ, a press edits
// it (docs/layout/visualizers.md#the-line-above-the-curve).
#pragma once

#include "UI/Layout/ArrowKeyNavigation.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

/** Message thread only. Up, Down, Home and End walk the rows, Return picks one. */
class EqEditPopover
    : public juce::Component
    , public PopoverContent
    , private juce::KeyListener {
public:
    struct Entry {
        juce::String eq; // node uuid
        juce::String name;
        juce::Colour colour;
        juce::AudioProcessorGraph::Node::Ptr node; // keeps the module of the row's curve alive until letGo()
        bool current = false;
    };
    class Row;

    EqEditPopover(std::vector<Entry> entries, std::function<void(const juce::String& eq)> onPick);
    ~EqEditPopover() override;

    /** A key the list does not use; true when it was used. Offered Escape first, so a solo ends before the list
     *  closes. */
    std::function<bool(const juce::KeyPress&)> onKey;

    static constexpr int kWidth = 250;
    static constexpr int kRowHeight = 24;
    static constexpr int kMostRowsShown = 13;

    /** Every curve lets go of its module. Before nodes leave the graph. */
    void letGo();
    bool growsFromOpener() const override { return true; }
    void focusCurrentRow();
    std::vector<juce::Button*> getRows() const;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyForTest(const juce::KeyPress& key) { return keyPressed(key, this); }

private:
    bool keyPressed(const juce::KeyPress& key, juce::Component* originating) override;
    using juce::Component::keyPressed;

    juce::Component list_;
    std::vector<std::unique_ptr<Row>> rows_;
    juce::Viewport viewport_;
    ScrollIntoViewOnFocus reveal_{viewport_};
    ArrowKeyNavigation arrows_{*this};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqEditPopover)
};

} // namespace synth::ui
