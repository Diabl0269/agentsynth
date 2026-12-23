#pragma once

#include "MainComponent/MakeASoundSampler.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

// The "Make a sound" panel (docs/timeline/take-comping.md#make-a-sound): a popover that grows out of the button that
// opened it, with one tile per way to turn the flattened clip into a sound. Each tile has Listen (hear it before
// anything changes) and Create. The panel knows nothing of the project: its owner answers both and says when the
// flattened clip is ready. Message thread only.
namespace synth::ui {

/** One way to make a sound: its name and a line on what it does, then Listen and Create. The tile itself is a Tab
 *  stop: Left and Right move to the next tile, Space listens, Enter creates. */
class MakeASoundTile : public juce::Component {
public:
    MakeASoundTile(synth::makeasound::Kind kind, const juce::String& blurb);

    synth::makeasound::Kind kind() const noexcept { return kind_; }
    void setReady(bool ready);
    juce::TextButton& listenButton() noexcept { return listen_; }
    juce::TextButton& createButton() noexcept { return create_; }

    std::function<void()> onListen;
    std::function<void()> onCreate;
    std::function<void(int)> onMove; // -1 / +1: the tile to the left / right

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    bool keyPressed(const juce::KeyPress& key) override;

    static constexpr int kPad = 10; // inside the tile
    static constexpr int kHeight = 124;

private:
    synth::makeasound::Kind kind_;
    juce::String title_, blurb_;
    juce::TextButton listen_{"Listen"};
    juce::TextButton create_{"Create"};
};

class MakeASoundPanel
    : public juce::Component
    , public PopoverContent {
public:
    static constexpr int kPad = 10; // round the tiles, and the gap between them
    static constexpr int kTileWidth = 188;
    static constexpr int kStatusHeight = 18;
    static constexpr int kSentenceHeight = 18;

    /** `sentence` says what Create makes; it heads the panel. */
    explicit MakeASoundPanel(juce::String sentence);
    ~MakeASoundPanel() override;

    bool growsFromOpener() const override { return true; }
    void onPopoverCancel() override;

    /** Listen / Create on a tile; both are refused (the tile's buttons are dimmed) until setReady(true). */
    std::function<void(synth::makeasound::Kind)> onListen;
    std::function<void(synth::makeasound::Kind)> onCreate;
    /** The panel is leaving (Escape or a press outside): stop what plays. */
    std::function<void()> onClosing;

    /** The flattened clip is ready (or failed, with `message` saying why); until then the tiles wait. */
    void setReady(bool ready, const juce::String& message = {});
    bool isReady() const noexcept { return ready_; }
    juce::String statusText() const { return status_; }
    juce::String sentenceText() const { return sentence_; }
    MakeASoundTile* tile(synth::makeasound::Kind kind);
    /** Puts the keyboard on the first tile, where Tab starts. */
    void focusFirstTile();
    /** Test seam: the index of the tile the arrows last asked the keyboard to move to (-1 before any). */
    int lastMovedToForTest() const noexcept { return lastMovedTo_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void moveFrom(MakeASoundTile& from, int direction);

    std::vector<std::unique_ptr<MakeASoundTile>> tiles_;
    juce::String sentence_, status_;
    bool ready_ = false;
    int lastMovedTo_ = -1;
};

} // namespace synth::ui
