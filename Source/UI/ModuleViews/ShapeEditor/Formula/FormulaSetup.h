#pragma once

// FormulaSetup.h -- what an opener hands the "Draw or type" box: what it is for, what it starts with and what Use does.
// Without the box itself, so an opener's header does not pull in the curve editor.
#include "Modules/WavetableOscillatorModule/TableSketch.h"
#include "UI/ModuleViews/ShapeEditor/ShapeToolKeys.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

enum class FormulaTarget { Lane, Lfo, Wavetable };

/** What an opener's box remembers from one opening to the next. */
struct FormulaBoxMemory {
    std::optional<wavetable::TableSketch> lastUsed;
    ShapeTool tool = DrawShape::Line;
    bool snaps = false;
    int gridAcross = 16, gridUp = 8;
    std::optional<double> cycleWidth;
};

struct FormulaSetup {
    FormulaTarget target = FormulaTarget::Lane;
    wavetable::TableSketch sketch; ///< what the box starts with
    juce::String place;            ///< what is being drawn, named beside the big editor's title: "Cutoff lane"
    /** Use was pressed, or Return, on something that can be used. */
    std::function<void(const wavetable::TableSketch&)> onUse;
    /** Wavetable: reads a sound file as a table, null when it cannot. Called on a worker thread. */
    std::function<wavetable::TablePtr(const juce::File&)> readSound;
    juce::Component* keysAnchor = nullptr; ///< where the tool keys' bindings are read from
    std::shared_ptr<FormulaBoxMemory> memory = std::make_shared<FormulaBoxMemory>();
};

/** The sketch of a shape that starts from a typed formula; empty text gives an empty one. */
wavetable::TableSketch typedSketch(const juce::String& text);

/** A ready-made formula of the Examples menu. */
struct FormulaExample {
    const char* name;
    const char* text;
};
const std::vector<FormulaExample>& formulaExamples(FormulaTarget target);

} // namespace synth::ui
