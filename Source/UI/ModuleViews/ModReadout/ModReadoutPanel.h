#pragma once

// The panel that says what a modulation source moves: a title and one row per knob (name, a bar of the knob's travel
// with the cables' reach, and the value with its unit). It draws nothing of its own window; ModDotPanelFrame does.
// docs/layout/visualizers.md.

#include "ModReadoutModel.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/MotionFramePump.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class ModReadoutPanel final
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    static constexpr int kWidth = 312;
    static constexpr int kRowHeight = 30;
    static constexpr int kTitleHeight = 20;
    static constexpr int kPadX = 8;
    static constexpr int kPadTop = 10;
    static constexpr int kPadBottom = 8;

    explicit ModReadoutPanel(const juce::String& sourceTitle);
    ~ModReadoutPanel() override;

    /** Redraws with `rows`, remaking the row controls only when the set of knobs changed; true when anything did. */
    bool setRows(const std::vector<ModReadoutRow>& rows);
    /** The rows as they are now, for the frames drawn while the values move. */
    std::function<std::vector<ModReadoutRow>()> read;
    /** Draws on display-rate frames until the values rest; the canvas tick calls it when they change. */
    void follow() { pump_.start(); }
    synth::ui::MotionFramePump& pump() noexcept { return pump_; }
    const std::vector<ModReadoutRow>& rows() const noexcept { return rows_; }
    juce::Button& rowButton(int index);
    void focusFirstRow();

    /** A row was clicked or Return pressed on it. */
    std::function<void(juce::AudioProcessorGraph::NodeID)> onRowChosen;
    /** Runs the frame's own close (Esc from a row bubbles to the frame already; this is for the owner). */
    std::function<void()> onDismiss;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void addTestModeState(juce::DynamicObject& into) const override;

private:
    class Row;
    void focusRow(const juce::Button& from, int step);
    juce::String title_;
    std::vector<ModReadoutRow> rows_;
    std::vector<std::unique_ptr<Row>> buttons_;
    FadeAmount rowsFade_{*this};
    MotionFramePump pump_{*this};
};

} // namespace synth::ui
