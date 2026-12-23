#pragma once

#include "AI/SongSteps/SongSteps.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {
class KeyboardTip;
}

namespace synth {

// The strip of a song's sections, one block per section, as wide as its bars (docs/ai/chat-component.md#the-song-card).
// The plan card draws it tall with names (Blocks), the finished card as a thin bar filled by energy (Bar). Every block
// has the tooltip of songsteps::sectionTipText. The strip is one Tab stop: Left and Right move the ringed block.
class SongSectionStrip
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    enum class Look { Blocks, Bar };
    static constexpr int kGap = 2;
    /** The painted height of a Bar block; the component is taller so the focus ring has room. */
    static constexpr int kBarHeight = 8;
    static constexpr int kBarComponentHeight = 16;

    explicit SongSectionStrip(Look look);
    ~SongSectionStrip() override;

    void setPlan(const songsteps::SongPlan& plan);

    int blockCount() const { return (int)blocks_.size(); }
    juce::Component* block(int index) const;
    /** The text painted on a Blocks block (empty when none fits). */
    juce::String shownLabel(int index) const;
    int currentIndex() const { return current_; }
    /** Moves the ringed block, clamped to the ends; the screen reader hears the block. */
    void setCurrent(int index);

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;

private:
    class Block;
    void describe();
    void showTip();

    const Look look_;
    std::vector<std::unique_ptr<Block>> blocks_;
    std::vector<int> bars_;
    juce::StringArray names_;
    int current_ = 0;
    std::unique_ptr<synth::ui::KeyboardTip> tip_; // the ringed mark's tip, while the keyboard is on the row
};

} // namespace synth
