#pragma once

#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/NonModalLabel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// The header-column cell of a take lane (docs/timeline/take-comping.md). The lane's clips are the clip lane area's
// (TimelineClipLaneArea); TimelineTakeLanes owns the cells and keeps them in step with the document.
namespace synth::ui {

class RestoredColourGlide;

/** The S on a take lane: the track header's solo look (a TextButton in the theme's solo colour, eased by the shared
 *  button state), a Tab stop whose Return and Space press it at once, and that tells its lane when it takes focus. */
class TakeSoloButton : public juce::TextButton {
public:
    TakeSoloButton();
    std::function<void()> onFocused;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType type) override;
};

/** One take lane's name, with a bar in the track's colour that is lit while the track plays something from it, and its
 *  S at the right (lit while this lane plays alone). It is the lane's keyboard stop. The empty lane under the last one
 *  has the same cell, dimmed and without an S. */
class TakeHeader
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    TakeHeader();
    ~TakeHeader() override;

    struct Content {
        juce::String label;
        juce::String title; // the screen-reader name
        juce::String tooltip;
        juce::Colour trackColour;
        bool playing = false; // the track plays some of this lane
        bool empty = false;   // the empty lane under the last one
    };
    void setContent(const Content& content);
    /** The S: lit when `soloed`; `title` is its screen-reader name, `tooltip` its hover text. */
    void setSolo(bool soloed, const juce::String& title, const juce::String& tooltip);
    /** The track colour as drawn now: it eases on a mute (DrawnMuted.h). */
    juce::Colour drawnColour() const;
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }

    std::function<void()> onFocused;
    std::function<void()> onSolo; // the S was pressed (click, Space or Enter)
    std::function<void(const juce::String&)> onRenamed;
    /** The cell may be gone when this returns (a key can delete the lane). */
    std::function<bool(const juce::KeyPress&)> onKey;
    std::function<void()> onMenu; // right-click, after the cell took the keys
    /** A press that may become a reorder drag, in screen y. */
    std::function<void(int)> onDragPress;
    std::function<void(int)> onDragMove;
    std::function<void()> onDragRelease;

    /** Opens the name for editing; false for the empty lane. */
    bool beginRename();
    juce::Label& nameLabel() noexcept { return name_; }
    TakeSoloButton& soloButton() noexcept { return solo_; }
    /** The strip on the bottom edge that resizes the track's lanes. */
    EdgeResizeHandle& heightHandle() noexcept { return heightHandle_; }
    /** True when the cell or its S holds the keyboard. */
    bool holdsFocus() const { return hasKeyboardFocus(true); }

    static constexpr int kSoloWidth = 22;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType type) override;
    void focusLost(FocusChangeType type) override;

private:
    // The colours that ease, as keys of colourGlide_.
    enum GlideKey { kTrackKey, kBarKey, kNameKey };
    juce::Colour restingBarColour(const Content& content) const;
    juce::Colour restingNameColour(bool playing) const;
    void colourName();

    TakeSoloButton solo_;
    NonModalLabel name_;
    EdgeResizeHandle heightHandle_;
    Content content_;
    std::unique_ptr<RestoredColourGlide> colourGlide_;
    bool pressed_ = false;
};

} // namespace synth::ui
