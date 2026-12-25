#pragma once

#include "PictureFadeOut.h"
#include "SongSectionDetailsText.h"
#include "SongSession.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {
class KeyboardTip;
}

namespace synth {

// The strip of a song's sections, one block per section, as wide as its bars (docs/ai/chat-component.md#the-song-card).
// The plan card draws it tall with names (Blocks), the finished card as a thin bar filled by energy (Bar). Every block
// has the tooltip of songsteps::sectionTipText. The strip is one Tab stop: Left and Right move the ringed block. A
// click or Return opens a section's details (SongSectionDetails draws them) and again closes them, Escape closes them,
// and while they are open Left and Right take them along. The open section's own tip is hidden. The hover wash and
// the open outline ease (FadeAmount).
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

    /** The section whose details are open, -1 for none. */
    int openIndex() const { return open_; }
    SongSectionRef openRef() const { return refOf(open_); }
    /** Opens `index`'s details, or closes them (-1, or a section with nothing to show). */
    void setOpen(int index) { applyOpen(index, true); }
    void toggleOpen(int index) { setOpen(index == open_ ? -1 : index); }
    /** Opens the section `ref` names with no motion (a card rebuilt by the chat). */
    void restoreOpen(const SongSectionRef& ref);
    bool canOpen(int index) const;
    /** How much of a block's open outline and hover wash is painted now, 0 to 1. */
    float openAmount(int index) const;
    float hoverAmount(int index) const;
    /** The open section changed; `animate` is false for a restore. */
    std::function<void(bool animate)> onOpenChanged;

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;

private:
    class Block;
    void describe();
    void showTip();
    void settleBlocks();
    void applyOpen(int index, bool animate);
    SongSectionRef refOf(int index) const;
    int indexOf(const SongSectionRef& ref) const;

    const Look look_;
    std::vector<std::unique_ptr<Block>> blocks_;
    std::vector<int> bars_;
    juce::StringArray names_;
    int current_ = 0;
    int open_ = -1;
    songsteps::SongPlan plan_;
    juce::String signature_; // what the blocks were built from
    PictureFadeOut oldPicture_;
    std::unique_ptr<synth::ui::KeyboardTip> tip_; // the ringed mark's tip, while the keyboard is on the row
};

} // namespace synth
