#pragma once

// NoteKeyStrip.h -- the By hand key map: an octave and a half of piano keys, each wearing the colour dot of the
// shape its notes go to. Clicking a key cycles its shape (none, then each shape in turn); two buttons beside it
// shift the octave.
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include <array>
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

/** One Tab stop. Left/Right move the focused key, Space or Return cycles it, Delete or Backspace clears it, Page
 *  Up/Down shift the octave. To a screen reader it is a group holding one button per key ("C4: ah"). */
class NoteKeyStrip
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kNumKeys = 18; // C to F an octave up
    static constexpr int kLowestBase = 0;
    static constexpr int kHighestBase = 108;
    static constexpr int kDefaultBase = 48; // C3

    NoteKeyStrip();
    ~NoteKeyStrip() override;

    /** What a key's notes go to, in names and tooltips: "shape" (the default) or "snapshot". */
    void setThing(const juce::String& thing);

    /** Fired with the note and its new shape (-1 = none) when the user changes a key. */
    std::function<void(int note, int shape)> onKeyChanged;

    /** `keys` is one entry per MIDI note (a shape index or -1); `shapeNames` names the shapes, in order;
     *  `shapeSlots` gives each shape's palette slot (missing ones use the shape's index). With `glide` (an undo or
     *  redo), a shape whose colour changed eases its dots from the colour drawn now to the new one. */
    void setKeys(const std::array<int8_t, 128>& keys, const juce::StringArray& shapeNames,
                 const std::vector<std::optional<juce::uint32>>& shapeColours = {},
                 const std::vector<int>& shapeSlots = {}, bool glide = false);
    /** Tests: the glide (keyed by shape index) and the colour shape `shape`'s dots are drawn in now. */
    RestoredColourGlide& colourGlide() noexcept { return colourGlide_; }
    juce::Colour getDrawnShapeColour(int shape) const;
    int getShapeFor(int note) const noexcept { return note >= 0 && note < 128 ? keys_[(size_t)note] : -1; }

    /** The lowest note shown, a C; clamped to kLowestBase..kHighestBase. */
    void setBaseNote(int note);
    int getBaseNote() const noexcept { return base_; }
    void shiftOctave(int octaves);

    /** Moves `note`'s key to the next shape (none -> first shape -> ... -> last shape -> none). */
    void cycle(int note);
    int getFocusedNote() const noexcept { return base_ + focused_; }

    /** The key button for `note` while it is shown, else null. */
    juce::Button* getKeyButton(int note) const;
    juce::Rectangle<int> getKeyBounds(int note) const;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class KeyButton;

    static bool isBlack(int semitone) noexcept;
    int keyAt(juce::Point<int> local) const;
    void assign(int note, int shape);
    void updateKeyNames();

    std::array<int8_t, 128> keys_{};
    juce::String thing_{"shape"};
    juce::StringArray shapeNames_;
    std::vector<std::optional<juce::uint32>> shapeColours_; ///< per shape; short or empty means palette colours
    std::vector<int> shapeSlots_;                           ///< per shape palette slot; short or empty: the index
    RestoredColourGlide colourGlide_{*this};
    juce::Colour restingShapeColour(int shape, const std::vector<std::optional<juce::uint32>>& colours,
                                    const std::vector<int>& slots) const;
    int base_ = kDefaultBase;
    int focused_ = 0;          // 0..kNumKeys-1
    bool clickedLast_ = false; // a click left the keys here, so Space still plays the song
    juce::OwnedArray<KeyButton> buttons_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoteKeyStrip)
};

} // namespace synth::ui
