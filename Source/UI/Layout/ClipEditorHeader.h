#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// ClipEditorHeader.h: the left end both clip editors (piano roll, drum machine) share, so the two views of one clip
// offer the same things in the same places: a "Clips" back chip, then the clip's name. Message thread only.
namespace synth::theme {
struct Theme;
}

namespace synth::ui {

/** The strip the back chip takes at the left of a clip editor header; the clip name starts after it. */
inline constexpr int kClipsBackSlotWidth = 60;
/** The slot in a header too narrow for the word: the chip keeps only its triangle. */
inline constexpr int kClipsBackCompactSlotWidth = 24;
/** The gap between the back chip's right edge and the clip name, the same in both clip editors. */
inline constexpr int kClipNameGapAfterBackChip = 8;

/** The "Drum machine | Piano roll" switch: its words, or two small pictures in a header too narrow for them. */
inline constexpr int kViewSwitchWidth = 184;
inline constexpr int kViewSwitchCompactWidth = 56;
/** The More button that holds what a narrow header has no room for. */
inline constexpr int kHeaderMoreWidth = 24;

/** The back chip's rect inside an editor header that starts at the editor's top left corner. */
inline juce::Rectangle<int> clipsBackChipBounds(int headerHeight, int slotWidth = kClipsBackSlotWidth) {
    return juce::Rectangle<int>(0, 0, slotWidth, headerHeight).reduced(3, 2);
}

/** Where the clip name starts: one gap after the back chip drawn in the header (either slot width). */
inline int clipEditorNameLeft(juce::Rectangle<int> backChip) noexcept {
    return backChip.getRight() + kClipNameGapAfterBackChip;
}

/** Chip, back triangle and "Clips" (drawn, never a glyph from a themed font). */
void paintClipsBackChip(juce::Graphics& g, const synth::theme::Theme& theme, juce::Rectangle<int> bounds, bool hovered);

/** Less room than this and paintClipEditorName draws nothing: a sliver would hold only a piece of an ellipsis. */
inline constexpr int kClipNameMinWidth = 24;

void paintClipEditorName(juce::Graphics& g, const synth::theme::Theme& theme, juce::Rectangle<int> bounds,
                         const juce::String& name);

/** The back chip as a real button, for an editor that does not paint its header controls itself. */
class ClipsBackButton final : public juce::Button {
public:
    explicit ClipsBackButton(const juce::String& tooltip);

    // Return runs at once (juce::Button's own trigger is asynchronous); Space stays the transport's.
    bool keyPressed(const juce::KeyPress& key) override;
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
};

} // namespace synth::ui
