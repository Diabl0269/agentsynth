#pragma once

#include "AI/SongSteps/SongDetailsText.h"
#include "SongTrackDots.h"
#include "UI/Layout/TextLinkButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

// What a built song's Details fold shows (docs/ai/chat-component.md#the-song-card): the request, the melody the song
// was built around and the track that plays it (with a "Show clip" button when the clip is still in the project),
// then one row per built track with a dot in the colour the timeline gives that track, and the sections and automation
// as quiet lines. It is one Tab stop; Cmd+C (or a right click) copies the same content as plain text.
class SongDetailsRows
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr float kFontSize = 12.0f;
    static constexpr int kPadX = 10;
    static constexpr int kPadY = 8;
    static constexpr int kRowGap = 4;
    static constexpr int kGlyphSide = 14;
    static constexpr int kDotSize = 8;

    SongDetailsRows();

    /** Replaces the rows. `clipInProject` says whether the melody's clip can still be found in the open project; the
     *  Show clip button shows only then. `trackColour` is the timeline's colour of a track by name (empty: the
     *  palette in track order). */
    void setDetails(const songsteps::SongDetails& details, bool clipInProject, SongTrackDots::ColourLookup trackColour);

    /** The height the rows need at `width`. */
    int heightFor(int width) const;
    /** The same content as plain text (what Cmd+C copies and a screen reader reads). */
    juce::String plainText() const { return plain_; }
    /** Where Cmd+C sends the text; the system clipboard unless a test swaps it. */
    void setCopySinkForTesting(std::function<void(const juce::String&)> sink) { copySink_ = std::move(sink); }

    /** The Show clip button was pressed. */
    std::function<void()> onShowClip;

    // Test hooks.
    synth::ui::TextLinkButton& showClipButton() { return showClip_; }
    /** The colour of the part row for the track named `name` (its dot), or a transparent colour when no such row. */
    juce::Colour partColour(const juce::String& name) const;
    int partRowCount() const;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    void lookAndFeelChanged() override { repaint(); }

private:
    enum class Kind { request, melody, part, note };
    struct Row {
        Kind kind = Kind::note;
        juce::String name; // the track's name for a part row
        int partIndex = -1;
        bool playsMelody = false;
    };
    struct Placed {
        juce::TextLayout text;
        int y = 0, height = 0, textX = 0;
        bool hasButton = false;
        int buttonY = 0;
    };

    std::vector<Placed> place(int width, bool withColours) const;
    juce::Colour colourOfPart(int partIndex) const;
    juce::Colour partTextColour(int partIndex) const;
    int melodyPartIndex() const;
    void copyAll() const;

    songsteps::SongDetails details_;
    bool clipInProject_ = false;
    SongTrackDots::ColourLookup trackColour_;
    std::vector<Row> rows_;
    juce::String plain_;
    std::function<void(const juce::String&)> copySink_;
    synth::ui::TextLinkButton showClip_{"Show clip", juce::Justification::centred, synth::ui::TextLinkRole::Secondary};
};

} // namespace synth
