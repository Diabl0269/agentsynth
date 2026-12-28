#pragma once

// DrumSequencerCardFixture.h -- a Drum Sequencer card on a canvas, with a Drum Kit beside it when a test cables one.
#include "../../Graph/CardBody/CardCanvas.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/DrumSequencerLink.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/ModuleViews/DrumSequencer/DrumSequencerCardView.h"
#include <algorithm>

namespace drumcard_test {

using namespace cardbody_test;
using synth::ui::DrumSequencerCardView;

inline constexpr int kKick = 36, kSnare = 38;
inline constexpr int kLeft = juce::ModifierKeys::leftButtonModifier;

inline void press(juce::Component& c, juce::Point<float> p, int mods = 0) {
    c.mouseDown(mouseAt(c, p, juce::ModifierKeys(kLeft | mods)));
    c.mouseUp(mouseAt(c, p, juce::ModifierKeys(mods)));
}

struct DrumCard {
    CardCanvas canvas;
    NodeID id;

    explicit DrumCard(int x = 40, int y = 40) {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        id = addSequencer(x, y);
        canvas.undo.getUndoManager().clearUndoHistory();
    }

    NodeID addSequencer(int x, int y) {
        const auto node = canvas.add(std::make_unique<synth::DrumSequencerModule>(), x, y);
        canvas.editor.updateComponents();
        return node;
    }
    NodeID addKit(int x, int y) {
        const auto node = canvas.add(synth::AIStateMapper::createModule("Drum Kit"), x, y);
        canvas.editor.updateComponents();
        canvas.undo.getUndoManager().clearUndoHistory();
        return node;
    }

    ModuleComponent& card(NodeID node) { return *canvas.card(node); }
    ModuleComponent& card() { return card(id); }
    DrumSequencerCardView& view(NodeID node) { return *synth::ui::drumSequencerViewOf(card(node)); }
    DrumSequencerCardView& view() { return view(id); }
    synth::ui::DrumMachineComponent& grid() { return view().getGrid(); }
    synth::DrumSequencerModule& module(NodeID node) {
        return *dynamic_cast<synth::DrumSequencerModule*>(canvas.processor(node));
    }
    synth::DrumSequencerModule& module() { return module(id); }
    const std::vector<synth::MidiNote>& notes(int pattern = 0) { return module().getPattern(pattern).clip.notes; }

    /** Enough of the card's 15 Hz ticks for the kit walk to have come round. */
    void tick(int times = 5) {
        for (int i = 0; i < times; ++i)
            for (auto* comp : canvas.editor.getModuleComponents())
                if (auto* v = comp != nullptr ? synth::ui::drumSequencerViewOf(*comp) : nullptr)
                    v->poll();
    }
    bool undo() {
        const bool did = canvas.undo.undo();
        tick();
        return did;
    }
    bool redo() {
        const bool did = canvas.undo.redo();
        tick();
        return did;
    }
    int undoSteps() {
        int steps = 0;
        while (canvas.undo.canUndo()) {
            canvas.undo.undo();
            ++steps;
        }
        for (int i = 0; i < steps; ++i)
            canvas.undo.redo();
        tick();
        return steps;
    }

    juce::Point<float> cell(int pitch, int step) {
        const int row = grid().rowOfPitch(pitch);
        EXPECT_GE(row, 0) << "pitch " << pitch << " has a row";
        return grid().cellBounds(row, step).toFloat().getCentre();
    }
    void click(int pitch, int step, int mods = 0) { press(grid(), cell(pitch, step), mods); }

    std::vector<int> stepsOf(int pitch, int pattern = 0) {
        std::vector<int> steps;
        for (const auto& note : notes(pattern))
            if (note.pitch == pitch)
                steps.push_back(juce::roundToInt(note.startBeat * 4.0));
        std::sort(steps.begin(), steps.end());
        return steps;
    }
    void set(const char* paramId, float value) {
        auto* param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&module(), paramId));
        ASSERT_NE(param, nullptr) << paramId;
        param->setValueNotifyingHost(param->convertTo0to1(value));
        tick(1);
    }
    float get(const char* paramId) {
        auto* param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&module(), paramId));
        return param != nullptr ? param->convertFrom0to1(param->getValue()) : -1.0f;
    }
    void connect(NodeID sequencer, NodeID kit) {
        canvas.editor.connectPorts(sequencer, 0, kit, 0, /*isMidi=*/true, /*recordUndo=*/false);
    }
};

using Steps = std::vector<int>;

} // namespace drumcard_test
