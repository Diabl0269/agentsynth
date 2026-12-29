#pragma once

// The Drum Kit card's pad grid: four pads a row, pad 1 top left, one Tab stop. A click plays a pad and picks it,
// Shift+click and the arrow keys pick it without a sound, Space and Return play the picked pad, H switches the picked
// pad's Shown off or on. A pad that is not shown leaves the grid and the pads after it move up. A right-click or
// Shift+F10 opens the pad menu; a sound dragged from the Sounds view drops onto the pad under the pointer.
// docs/modules/drum-kit.md#the-card.

#include "Modules/DrumKit/DrumKitModule.h"
#include "Music/MusicalScale.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/HitLight.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Library/SoundBrowser/SoundDropAdapter.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class AppUndoManager;

namespace synth::ui {

class RestoredColourGlide;

class DrumPadGrid
    : public juce::Component
    , public juce::TooltipClient
    , public synth::testmode::StateSource
    , public KeyboardContextMenuProvider
    , public KeyboardColourProvider
    , public SoundDropAdapter
    , public juce::FileDragAndDropTarget {
public:
    static constexpr int kColumns = 4;
    static constexpr int kGap = 4;
    static constexpr int kTallPad = 44;
    static constexpr int kShortPad = 38;
    static constexpr int kTallPadLimit = 16; // above this many pads they are short
    static constexpr int kRingRoom = 6; ///< how far the grid stands out of its pads on every side, for its focus ring
    static constexpr double kRingSlideMs = 120.0;
    static constexpr double kShrinkMs = 110.0; ///< a pad leaving shrinks (ease-in)
    static constexpr double kSlideMs = 160.0;  ///< the others make room
    static constexpr double kReducedMs = 80.0; ///< Reduce Motion: the pad fades in place

    /** The pads' height for `count` shown pads; the grid is kRingRoom taller above and below. */
    static int heightFor(int count);

    /** Asked with a local point: true lets a press there pass through to the parent (a parked cable's dot). */
    std::function<bool(juce::Point<int> local)> declinesPress;

    /** The kit must outlive this. */
    explicit DrumPadGrid(DrumKitModule& kit);
    ~DrumPadGrid() override;

    /** The picked pad, 0-based; one of the pads within the count. It stays picked after its Shown switch goes off,
     *  so the switch can be turned back on from its controls. */
    int picked() const noexcept { return picked_; }
    /** Where a pad tile paints its colour dot, name, kind mark and a parked cable's dot, in `tile`'s own space. The dot
     *  stands on the tile's right edge, level with its middle; the name is trimmed to clear it. */
    static juce::Rectangle<float> colourDotBounds(juce::Rectangle<int> tile);
    static juce::Rectangle<int> nameBounds(juce::Rectangle<int> tile);
    static juce::Rectangle<float> kindMarkBounds(juce::Rectangle<int> tile, bool instrument);
    static juce::Rectangle<float> parkedDotBounds(juce::Rectangle<int> tile);
    /** H on the grid: asks the owner to flip pad `index`'s Shown switch. */
    std::function<void(int index)> onToggleShown;
    /** The recolour key on the grid: asks the owner for pad `index`'s colour picker. */
    std::function<void(int index)> onPickColour;
    /** Re-reads the pad colours; once per poll, so an undo or redo eases them and a later edit does not. */
    void refreshColours();
    /** The colour pad `index`'s dot is drawn in now. */
    juce::Colour drawnColour(int index) const;
    void setUndoManager(AppUndoManager* undo); // an undo or redo of a colour eases
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }
    /** How many pads the grid draws (the shown ones within the count). */
    int visibleCount() const noexcept { return (int)order_.size(); }
    bool isPadVisible(int index) const noexcept;
    /** True while pads slide to make room for one that left or came back. */
    bool isSliding() const noexcept { return sliding_; }
    /** Test seam: the slide's driver, to step or finish it without VBlank frames. */
    AnimationDriver& slideDriverForTest() noexcept { return slide_; }
    /** Picks `index` (clamped to the shown pads); `play` also plays it. */
    void pick(int index, bool play);
    /** Called after every pick with the pad and whether it played. */
    std::function<void(int index, bool played)> onPicked;
    /** The pad under the pointer, or -1. */
    int hovered() const noexcept { return hovered_; }
    /** True when the picked pad was reached by a key and the pointer, a click or a focus loss has not taken over. */
    bool pickedByKey() const noexcept { return pickedByKey_; }
    /** The pointer moved onto another pad (or off the pads), a key picked a pad, or the grid lost keyboard focus. */
    std::function<void()> onPointerOrFocusChanged;
    /** Right-click or Shift+F10 on pad `index` (already picked); `keyboard` anchors the menu at the pad. */
    std::function<void(int index, bool keyboard)> onContextMenu;
    /** A sound was dropped on pad `index`. */
    std::function<void(int index, const juce::File& file)> onFileDropped;
    /** The pad a sound drag is over changed (dropTarget()). */
    std::function<void()> onDropTargetChanged;
    /** Test mode: adds the pads area's own fields (the Pads row's geometry) to this component's state. */
    std::function<void(juce::DynamicObject& into)> addAreaTestState;
    /** The pad a sound being dragged would land on now, or -1. */
    int dropTarget() const noexcept { return dropTarget_; }

    /** The title of the module instrument pad `index` plays, empty when it is gone. */
    std::function<juce::String(int index)> instrumentName;

    /** The kind marks at a tile's top right: a wave for a file pad, piano keys for an instrument pad. Each has its own
     *  opacity per pad. */
    enum class Mark { Wave = 0, Keys = 1 };
    static constexpr int kMarkCount = 2;
    /** How opaque pad `index`'s `mark` is drawn now: 0 to 1, a fade follows a change of the pad's kind. */
    float markAlpha(int index, Mark mark) const noexcept;
    /** How much of pad `index`'s wave mark is drawn, 0 to 1: it grows from its centre outward on the way in and shrinks
     *  into it on the way out. Always 1 under Reduce Motion (the mark only fades). */
    float waveReveal(int index) const noexcept;
    /** The clip that shows `reveal` of a wave mark at `mark`: a band centred on the mark, full height. */
    static juce::Rectangle<float> waveRevealClip(juce::Rectangle<float> mark, float reveal);
    /** True while a mark is fading in or out. */
    bool isMarkFading() const noexcept { return markFade_.isRunning(); }
    /** Test seam: the marks' fade, to step or finish it without VBlank frames. */
    AnimationDriver& markDriverForTest() noexcept { return markFade_; }

    /** The song key the pads follow (unset: none). */
    std::function<std::optional<synth::MusicalScale>()> songKey;
    /** Re-reads the note each following pad sounds; cheap when nothing moved. */
    void refreshNotes();
    /** The note on pad `index`'s tile, empty when it shows none. */
    juce::String noteShown(int index) const;
    /** True when the song key moved pad `index` off its own note. */
    bool noteMoved(int index) const;
    /** How opaque pad `index`'s note is drawn now, 0 to 1. */
    float noteAlpha(int index) const noexcept { return notes_[(size_t)index].alpha; }
    /** Test seam: the notes' fade, to step or finish it without VBlank frames. */
    AnimationDriver& noteDriverForTest() noexcept { return noteFade_; }

    /** Re-reads the pad count, names and kinds. */
    void refresh();

    /** Local bounds of pad `index` (empty while it is not shown). */
    juce::Rectangle<int> padBounds(int index) const;
    /** The pad under `p` (local), or -1. */
    int padAt(juce::Point<int> p) const;
    /** What a screen reader says for pad `index`: "Snare pad, built-in sound, 2 of 8". */
    juce::String padTitle(int index) const;
    juce::String padTooltip(int index) const;
    /** How brightly pad `index` is lit by its last hit, 0 to 1. */
    float lightLevel(int index) const { return lights_.level(index); }
    /** The brightest light among the pads that are not drawn, and that pad's colour (level 0: none). */
    std::pair<float, juce::Colour> hiddenLight() const;
    /** A pad that is not drawn lit up, faded or went out. */
    std::function<void()> onHiddenLightChanged;
    /** Test seam: the watcher, to step without VBlank frames. */
    HitLights& lightsForTest() noexcept { return lights_; }
    /** The child that stands for pad `index` to a screen reader (hidden beyond the count). */
    juce::Component& padCell(int index);
    /** Where the selection ring is drawn now (it slides between pads). */
    juce::Rectangle<float> ringBounds() const noexcept { return ringRect_; }

    juce::String getTooltip() override;
    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void addTestModeState(juce::DynamicObject& into) const override;
    bool showContextMenuForKeyboardFocus() override;
    bool openColourForKeyboardFocus() override;

    // While a sound is dragged only the pads hit-test, so a drop in a gap reaches the card and the canvas.
    bool hitTest(int x, int y) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    class Cell;
    friend class Cell;

    void paintPad(juce::Graphics& g, int index, juce::Rectangle<int> area) const;
    void paintNote(juce::Graphics& g, int index, juce::Rectangle<int> area) const;
    void startNoteFade(bool appearing);
    void stepNotes(float t);
    juce::String linkedModule(int index) const;
    void moveRingTo(int index, bool animate);
    void setDropTarget(int index);
    bool isSoundDragLive() const;
    void paintDropOutlines(juce::Graphics& g) const;
    int slotOf(int pad) const noexcept;
    void layoutCells();
    void startSlide(const std::array<juce::Rectangle<int>, synth::drums::kMaxPads>& before);
    void stepSlide(float t);
    void finishSlide();
    bool pickKey(const juce::KeyPress& key);
    void retargetMarks();
    void wireLights();
    juce::Rectangle<int> padArea() const { return getLocalBounds().reduced(kRingRoom); }
    void stepMarks(float t);

    DrumKitModule& kit_;
    std::array<std::unique_ptr<Cell>, synth::drums::kMaxPads> cells_;
    int count_ = 0;
    std::vector<int> order_; ///< the pads drawn, in order: the shown ones within the count
    bool laidOut_ = false;
    bool sliding_ = false;
    int slideWidth_ = 0;
    bool slideReduced_ = false;
    std::array<std::pair<juce::Rectangle<float>, juce::Rectangle<float>>, synth::drums::kMaxPads> moves_;
    AnimationDriver slide_;
    int picked_ = 0;
    int hovered_ = -1;
    bool pickedByKey_ = false;
    std::optional<juce::Point<int>> lastPointer_; // where the last pointer report was, while it is over the grid
    int auditioned_ = -1;
    int dropTarget_ = -1;
    juce::Rectangle<float> ringRect_;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver ringSlide_;
    using MarkAlphas = std::array<std::array<float, kMarkCount>, synth::drums::kMaxPads>;
    MarkAlphas markAlpha_{}, markFrom_{}, markTarget_{};
    bool markReduced_ = false;
    AnimationDriver markFade_;
    struct NoteMark {
        juce::String text;
        bool moved = false;
        float alpha = 0.0f, from = 0.0f, target = 0.0f;
    };
    std::array<NoteMark, synth::drums::kMaxPads> notes_{};
    AnimationDriver noteFade_;
    std::array<juce::Colour, synth::drums::kMaxPads> colours_{};
    std::unique_ptr<RestoredColourGlide> colourGlide_; // made by the constructor
    HitLights lights_{*this};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumPadGrid)
};

} // namespace synth::ui
