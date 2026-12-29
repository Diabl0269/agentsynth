#pragma once

// FormulaPanelTable.h -- what the "Draw or type" box has besides when it is grown for a wavetable.
#include "FormulaPanel.h"
#include "FrameStack.h"
#include "FrameStrip.h"
#include "HarmonicBars.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"

namespace synth::ui {

struct FormulaPanel::TableParts {
    FrameStack stack;
    juce::Label betweenLabel{{}, "Between frames"}, tidyLabel{{}, "Tidy up"}, changeLabel{{}, "Change"},
        harmonicsLabel{{}, "Harmonics"};
    CardSegmentedSwitch between{"Between frames", {"Fade", "Harmonics"}};
    std::vector<std::unique_ptr<BoxIconButton>> tidy; ///< in wavetable::Tidy's order
    FrameStrip frames;
    CardSegmentedSwitch change{"Change", {"This frame", "All frames"}};
    HarmonicBars harmonics;
    CardSegmentedSwitch levelOrPhase{"Harmonics show", {"Level", "Phase"}};
    juce::TextButton load{"Load a sound..."};
    std::unique_ptr<juce::FileChooser> chooser;
    std::optional<wavetable::TableSketch> beforeBars; ///< the sketch as a drag over the bars began
    wavetable::HarmonicChanges movedBars;             ///< by that drag
};

} // namespace synth::ui
