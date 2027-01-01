#pragma once

// The one curve every curve view edits: the response curve of one attenuverter, or of one Macros knob, found by its
// node id on every read and write so a view never holds a pointer into a processor that undo or a delete may free.

#include "Modules/ModCurve.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class GraphEditor;

namespace synth::ui {

class ModCurveEditTarget {
public:
    ModCurveEditTarget(GraphEditor& editor, juce::AudioProcessorGraph::NodeID attenuverter);
    /** The response curve of knob `knobIndex` (0-based) of the Macros bank at `macroBank`. */
    static std::shared_ptr<ModCurveEditTarget> forMacroKnob(GraphEditor& editor,
                                                            juce::AudioProcessorGraph::NodeID macroBank, int knobIndex);

    /** The canvas the curve is on, or null once it is gone. */
    GraphEditor* editor() const noexcept;
    /** The attenuverter's id; a macro knob's target answers its bank's id. */
    juce::AudioProcessorGraph::NodeID attenuverterId() const noexcept { return atten_; }
    bool isMacroKnob() const noexcept { return knob_ >= 0; }
    /** The knob this edits (0-based), or -1 for an attenuverter. */
    int knobIndex() const noexcept { return knob_; }
    /** The key every glyph of this curve shares in the morph store (ModCurveGlyphMorph.h). */
    juce::uint64 identity() const noexcept { return identityOf(atten_, knob_); }
    /** The same key for an attenuverter (`knobIndex` -1) or knob `knobIndex` of a Macros bank. */
    static juce::uint64 identityOf(juce::AudioProcessorGraph::NodeID node, int knobIndex = -1) noexcept;
    /** False once the attenuverter (or bank) or the editor is gone. */
    bool exists() const;
    /** Empty when the attenuverter is gone. */
    std::optional<synth::ModCurve> read() const;

    /** Opens one undo step; every `apply` until `commitGesture` belongs to it. */
    void beginGesture();
    void commitGesture();
    /** Sets the curve and repaints the canvas. A vanished node or an equal curve changes nothing. */
    void apply(const synth::ModCurve& curve);
    /** begin + apply + commit: a preset click or Reset. Adds no undo step when the curve is already equal. */
    void setOnce(const synth::ModCurve& curve);

    /** "Cutoff" style names behind any macro ports; empty when unknown. */
    juce::String sourceName() const;
    juce::String destinationName() const;
    /** "Curve: <source> to <destination>". */
    juce::String title() const;

    /** Runs `hook` after any view changed this attenuverter's curve, for as long as the returned handle lives: how the
     *  box, the window and the chips stay in step. Message thread only. */
    std::shared_ptr<void> watchChanges(std::function<void()> hook) const;

    /** Runs `hook` after every undo or redo for as long as the returned handle lives (null with no undo manager). */
    std::shared_ptr<void> watchRestore(std::function<void()> hook) const;

private:
    juce::Component::SafePointer<GraphEditor> editor_;
    juce::AudioProcessorGraph::NodeID atten_;
    int knob_ = -1;                     ///< >= 0: `atten_` is a Macros bank and this is the knob.
    std::shared_ptr<void> undoGesture_; ///< AppUndoManager::Gesture, between beginGesture and commitGesture.
};

} // namespace synth::ui
