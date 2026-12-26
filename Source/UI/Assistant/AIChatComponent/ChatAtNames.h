#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth {

/**
 * The list of names that opens above the request field when the user types `@` and a letter (docs/ai/chat-component.md
 * #selection-as-context): cards, tracks, clips, presets and sounds that match what follows the `@`. It is not a popup
 * menu: the field keeps the keys, and the chat hands it Up, Down, Return, Tab and Escape while it shows
 * (handleKey). A pick takes the `@word` out of the field and hands the name on (`picked`); the chat adds its chip.
 */
class ChatAtNames
    : public juce::Component
    , private juce::TextEditor::Listener
    , private juce::Timer {
public:
    /** One row: the name, the kind word shown after it ("card", "track", "clip", "preset", "sample") and the detail the
     *  chip carries (empty for most). */
    struct Choice {
        juce::String name, kind, detail;
        juce::String id = {}; ///< the card's, track's or clip's id (namelinks::PartRef)
    };
    static constexpr int kMaxRows = 8;
    static constexpr int kRowHeight = 24; ///< the chips' own height
    static constexpr int kSlidePx = 8;

    explicit ChatAtNames(juce::TextEditor& field);
    ~ChatAtNames() override;

    /** Where the matches come from: every name that contains `query`, best first (the list shows the first eight). */
    std::function<std::vector<Choice>(const juce::String& query)> find;
    /** A row was picked; its `@word` is already out of the field. */
    std::function<void(const Choice&)> picked;

    /** Reads the field again (its text and caret): opens, narrows or closes the list. The field's own change
     *  notification calls it, and a timer while the list shows (the caret moves without a notification). */
    void update();
    /** Gives the list Up, Down, Return, Tab and Escape while it shows; false for any other key or while closed. */
    bool handleKey(const juce::KeyPress& key);
    void close();

    bool isOpen() const noexcept { return open_; }
    /** The word after the `@` as typed, "" when closed. */
    const juce::String& query() const noexcept { return query_; }
    int lit() const noexcept { return open_ ? lit_ : -1; }
    /** The rows as "Reverb · card|Reverb Hall · preset", for test mode. */
    juce::String rowsText() const;
    /** Picks row `index` as a click does. */
    void pickRow(int index);
    /** The lit row's text, "Reverb, card"; empty when closed. */
    juce::String litSpoken() const;
    /** A row component, for tests (null past the end). */
    juce::Component* rowComponent(int index) const;
    /** Rows with a size of their own out of all rows, "2/2", for test mode; empty when closed. */
    juce::String laidOutText() const;
    /** Test seam: ends the opening slide where it is heading. */
    void completeSlideForTest() { slide_.completeForTest(); }
    bool isSlideRunningForTest() const { return slide_.isRunning(); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class RowView;

    void textEditorTextChanged(juce::TextEditor&) override { update(); }
    void textEditorFocusLost(juce::TextEditor&) override { close(); }
    void timerCallback() override { update(); }

    void show(std::vector<Choice> rows);
    void place();
    void setLit(int index, bool speak);
    void rebuildRows();

    juce::TextEditor& field_;
    std::vector<Choice> rows_;
    std::vector<std::unique_ptr<RowView>> views_;
    juce::String query_;
    int at_ = 0;
    int lit_ = 0;
    bool open_ = false;
    juce::Rectangle<int> home_;
    juce::VBlankAnimatorUpdater updater_{this};
    synth::ui::AnimationDriver slide_;
    synth::ui::FadeVisibility fade_;
};

} // namespace synth
