#pragma once

// PerNoteBar.h -- the per-note settings of a morph map, in the shape editor's bottom bar and in the snapshots panel:
// "Notes move the cursor" (Off, By hand, By pitch, Random), Smoothness (Hard to Smooth) and, for By hand, the key strip
// with its octave buttons. A line of hint text fades in under the mode row when the chosen mode cannot work yet (no
// Pitch cable) or the settings are greyed.
#include "NoteKeyStrip.h"
#include "ShapeListAdapter.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/** Every change goes to the adapter live, and each click, key step or slider drag is one undo step (choosing By hand
 *  or By pitch also cables the Filter's Pitch input, in the same step). The key and hint rows keep their slots when
 *  hidden, so nothing moves when they fade in or out. The hint follows the cabling at 10 Hz while a mode is on, since a
 *  cable changed elsewhere is not a change of the shape list. Message thread only. */
class PerNoteBar
    : public juce::Component
    , private juce::Timer {
public:
    static constexpr int kRowHeight = 36;
    static constexpr int kKeyRowHeight = 60;
    static constexpr int kHintHeight = 18;
    static constexpr int kGap = 8;
    static constexpr int kHeight = kRowHeight + kHintHeight + kGap + kKeyRowHeight;

    struct Look {
        /** Rows under each other for a narrow panel. The hint and the key row then take room only while they show:
         *  the bar's height follows their fades (getStackedHeight, onHeightChanged). */
        bool stacked = false;
        int stackedWidth = 0;          ///< the panel's, which says whether a hint takes one line or two
        juce::String mover = "cursor"; ///< what the notes move
        juce::String thing = "shape";  ///< what a note goes to
        juce::String module = "the Filter";
        juce::String glideKey = "perNote/smoothness"; ///< unique per surface: the undo glide keeps values by it
    };

    /** `adapter` must outlive the bar and hasPerNote(). */
    explicit PerNoteBar(ShapeListAdapter& adapter)
        : PerNoteBar(adapter, Look()) {}
    PerNoteBar(ShapeListAdapter& adapter, Look look);
    ~PerNoteBar() override;

    /** Re-reads the settings and the shape names from the adapter (a change made elsewhere, such as undo). */
    /** With `glide` (an undo or a colour pick), the key strip's dots ease to the new shape colour. */
    void refresh(const std::vector<ShapeItem>& shapes, bool glide = false);
    /** Fired after the bar wrote to the adapter. */
    std::function<void()> onEdited;

    /** Greys every control and shows `reason` in the hint's place; empty lets them work again. */
    void setBlocked(const juce::String& reason);
    bool isBlocked() const noexcept { return blocked_.isNotEmpty(); }

    /** Ends running fades where they are heading, for a bar that is about to appear as a whole. */
    void landRows();
    /** Stacked: the height the rows take now, eased with their fades, and a call whenever it changed. */
    float getStackedHeight() const;
    std::function<void()> onHeightChanged;
    /** The controls the keys can reach now, in order; none while greyed. */
    std::vector<juce::Component*> getTabStops();

    CardSegmentedSwitch& getModeSwitch() noexcept { return mode_; }
    juce::Slider& getSmoothness() noexcept { return *smoothness_; }
    NoteKeyStrip& getKeyStrip() noexcept { return keys_; }
    juce::TextButton& getOctaveDown() noexcept { return octaveDown_; }
    juce::TextButton& getOctaveUp() noexcept { return octaveUp_; }
    juce::Label& getHint() noexcept { return hint_; }
    /** True while the hint line is logically shown, even mid-fade. */
    bool isHintShown() const { return hintFade_->isShown(); }
    /** True while the key row is logically shown (By hand), even mid-fade. */
    bool isKeyRowShown() const { return keyRowFade_->isShown(); }

    void resized() override;
    void paint(juce::Graphics& g) override;

private:
    void write(const std::function<void(MorphPerNote&)>& change, bool undoStep);
    void showKeyRow(bool shown);
    void updateHint(const MorphPerNote& perNote);
    juce::String hintFor(const MorphPerNote& perNote) const;
    void layOutWide();
    void fitHint();
    float hintRoom() const;
    void layOutStacked();
    void heightMoved();
    void lookAndFeelChanged() override;
    void timerCallback() override;

    ShapeListAdapter& adapter_;
    const Look look_;
    juce::String blocked_;
    CardSegmentedSwitch mode_;
    std::unique_ptr<juce::Slider> smoothness_; // a FineDragSlider, made in the constructor
    NoteKeyStrip keys_;
    juce::TextButton octaveDown_{"<"};
    juce::TextButton octaveUp_{">"};
    juce::Label hint_;
    std::unique_ptr<FadeVisibility> keyRowFade_;
    std::unique_ptr<FadeVisibility> hintFade_;
    juce::Component secondLine_; // paints nothing: its fade is the room of the hint's second line
    std::unique_ptr<FadeVisibility> secondLineFade_;
    bool dragging_ = false;
    bool laidOut_ = false;
    bool refreshed_ = false;
    juce::Rectangle<int> labelArea_, hardArea_, smoothArea_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PerNoteBar)
};

} // namespace synth::ui
