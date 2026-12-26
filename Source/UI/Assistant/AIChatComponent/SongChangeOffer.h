#pragma once

#include "PictureFadeOut.h"
#include "ThinkingDots.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth {

/** Its buttons, in the order they are drawn. */
enum class SongOfferAction : int { primary, middle, secondary };

/** What the box says, in plain words; the chat fills it (AIChatComponentSteer.cpp). */
struct SongChangeOfferView {
    struct Row {
        juce::String label, value;
        bool operator==(const Row&) const = default;
    };
    using Action = SongOfferAction;

    bool shown = false;
    int serial = 0;        // the question the buttons answer: a press for an older one is dropped
    juce::String request;  // "You: ..."; empty when the box is not about a message
    bool working = false;  // the moving dots
    std::vector<Row> rows; // "Remove" / "Keys"
    juce::String message;  // a sentence under the rows
    bool warning = false;  // the sentence is about something that went wrong
    juce::String primary, primaryTooltip, middle, middleTooltip, secondary, secondaryTooltip; // empty text: no button
    bool primaryEnabled = true;
    bool question = false; // a press here replaces something: the keys go to `secondary`
    bool operator==(const SongChangeOfferView&) const = default;

    /** Everything the box says, for a screen reader. */
    juce::String spoken() const;
};

// The box under a song card's steps where a change to that song is worked out, offered, asked about and followed
// (docs/ai/song-steps.md#steering-a-build). The card fades it in and gives it heightFor(); content that changes while
// it shows cross-fades and the height glides with it. Buttons are Tab stops in the order they are drawn.
class SongChangeOffer : public juce::Component {
public:
    static constexpr int kButtonHeight = 24;

    SongChangeOffer();
    ~SongChangeOffer() override;

    std::function<void(int serial, SongChangeOfferView::Action)> onAction;
    std::function<void()> onHeightChanged; // each frame of a content change

    void setView(const SongChangeOfferView& view);
    const SongChangeOfferView& view() const { return view_; }
    int heightFor(int width) { return juce::roundToInt(shownHeight(width)); }
    void applyColours(const juce::Component& themed);

    void paint(juce::Graphics& g) override;
    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    juce::TextButton& buttonForTesting(SongChangeOfferView::Action action);

private:
    int layoutFor(int width, bool apply);
    int layoutButtons(int width, int y, bool apply);
    float shownHeight(int width);
    void rebuildRows();
    void crossFadeFrame();

    SongChangeOfferView view_;
    juce::Label requestLabel_, messageLabel_;
    struct RowLabels {
        juce::Label name, value;
    };
    std::vector<std::unique_ptr<RowLabels>> rows_;
    ThinkingDots dots_;
    juce::TextButton primary_, middle_, secondary_;
    juce::VBlankAnimatorUpdater vblank_{this};
    PictureFadeOut was_;
    float heightFrom_ = 0.0f;
    juce::Colour fill_, border_, accent_, muted_, text_, warning_, textOnAccent_;
};

} // namespace synth
