#pragma once

// FormulaPanel.h -- the "Draw or type" box: pens over a picture that takes strokes and points, and the line of maths
// that makes the same shape. Whichever side is edited, the other follows. One box for the automation lanes, the LFO
// and the Wavetable; what differs is FormulaSetup. It grows in place into a big editor (for a wavetable, with its
// frames and harmonics) and back. It changes nothing until Use, and closes itself afterwards. Open it through
// FormulaPopover.
#include "DrawPenRow.h"
#include "FormulaField.h"
#include "FormulaSetup.h"
#include "SketchHistory.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <memory>

namespace synth::ui {

class CurveEditorComponent;

class FormulaPanel
    : public juce::Component
    , public PopoverContent {
public:
    static constexpr int kWidth = 290;
    static constexpr int kHeight = 282; ///< with a formula of one line; the field and the box grow with it
    static constexpr double kFitMs = 160.0;
    static constexpr double kGrowMs = 220.0;

    explicit FormulaPanel(FormulaSetup setup);
    ~FormulaPanel() override;

    /** Types `text` into the field, as the Examples menu does. */
    void setText(const juce::String& text);
    /** Return, or the Use button: hands the sketch over and closes. Does nothing but say why on a mistake. */
    void use();
    const wavetable::TableSketch& getSketch() const noexcept { return sketch_; }

    /** The big editor, or back to the small box. */
    void setGrown(bool grown);
    bool isGrown() const noexcept { return grown_; }

    FormulaField& getField() noexcept { return field_; }
    CurveEditorComponent& getPicture() noexcept { return picture_; }
    DrawPenRow& getPens() noexcept { return pens_; }
    juce::Button& getSnapButton() noexcept { return snap_; }
    juce::Button& getGrowButton() noexcept { return grow_; }
    juce::TextButton& getGridButton() noexcept { return grid_; }
    juce::TextButton& getExamplesButton() noexcept { return examples_; }
    juce::TextButton& getSaveButton() noexcept { return save_; }
    juce::TextButton& getCancelButton() noexcept { return cancel_; }
    juce::TextButton& getUseButton() noexcept { return use_; }
    juce::String getHint() const { return hint_.getText(); }
    bool showsMistake() const noexcept { return mistake_; }
    juce::PopupMenu makeExamplesMenu();
    juce::PopupMenu makeGridMenu();
    /** The big wavetable editor's own parts; null until it is first grown for a wavetable. */
    struct TableParts;
    TableParts* getTableParts() noexcept { return table_.get(); }
    /** Moves a running growth to `ms` after its start. */
    void stepGrowthForTest(double ms) { size_.stepForTest(ms); }

    bool growsFromOpener() const override { return true; }
    juce::Point<int> largestSize() const override;
    bool staysWhileAppIsBehind() const override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void parentHierarchyChanged() override;
    void lookAndFeelChanged() override;

private:
    /** Which side a change came from: that side already shows it. */
    enum class From { field, picture, elsewhere };
    struct Slot {
        juce::Component* part;
        juce::Rectangle<int> small, big;
        bool onlyBig = false;
    };

    // FormulaPanel.cpp
    void buildControls();
    void read();
    void edit(const std::function<void(wavetable::TableSketch&)>& change);
    void show(From from);
    void say(const juce::String& note);
    juce::String restingHint() const;
    bool applyPenToSelection();
    void applyGrid();
    void setSnaps(bool snaps);
    void stepHistory(HistoryKey step);
    void save();
    void applyColours();
    void applyFonts();

    // FormulaPanelLayout.cpp
    void fitField(bool atOnce = false);
    void glideTo(float grown, int fieldHeight, double ms);
    juce::Point<int> smallSize() const;
    juce::Point<int> bigSize() const;
    void addSmallSlots(std::vector<Slot>& slots) const;
    std::vector<Slot> slotsFor();
    void placeAll();
    void takeKeysOnce();

    // FormulaPanelTable.cpp
    void buildTable();
    void showTable();
    void placeTable(std::vector<Slot>& slots, juce::Rectangle<int> left, juce::Rectangle<int>& right);
    void loadSound();
    void readSoundInto(const juce::File& file, bool replacesAll);

    FormulaSetup setup_;
    wavetable::TableSketch sketch_;
    SketchHistory history_;
    bool mistake_ = false;
    juce::String note_; ///< a message that stands until the next change

    juce::Label title_{"title", "Draw or type"};
    juce::Label place_;
    BoxIconButton snap_, grow_;
    juce::TextButton grid_;
    DrawPenRow pens_;
    std::unique_ptr<CurveEditorComponent> pictureOwned_;
    CurveEditorComponent& picture_;
    FormulaField field_;
    juce::Label hint_;
    juce::TextButton examples_, save_{"Save..."}, cancel_{"Cancel"}, use_;
    std::unique_ptr<TableParts> table_;
    WindowSnapKey snapKey_;

    bool grown_ = false;
    float grownShown_ = 0.0f; ///< 0 the small box, 1 the big editor, between while it grows
    juce::Point<int> room_;   ///< the most the screen has for the big editor
    int fieldHeight_ = FormulaField::kOneLineHeight, fieldHeightWanted_ = FormulaField::kOneLineHeight;
    std::optional<juce::VBlankAnimatorUpdater> vblank_;
    AnimationDriver size_;
    bool tookKeys_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormulaPanel)
};

} // namespace synth::ui
