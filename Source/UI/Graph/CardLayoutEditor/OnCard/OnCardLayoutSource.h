#pragma once

// What the on-card editor asks of the thing it edits, on top of CardLayoutEditorSource: where its card is, how wide its
// content needs to be, and how a session ends. A module card's source is BuiltInCardLayoutSource; a folded macro's
// face is MacroFaceLayoutSource.

#include "OnCardAddControlModel.h"
#include "UI/Graph/CardLayoutEditor/CardLayoutEditorSource.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

class MacroControlModule;

namespace synth {
struct MacroFaceHeader;
}

namespace synth::ui {

/** The Macros knob a control is, for the panel's Name, Polarity and curve fields. */
struct OnCardMacroKnob {
    const MacroControlModule* module = nullptr;
    int index = -1;
    juce::AudioProcessorGraph::NodeID node;
};

/** The two ways a macro's face can be grouped by module: side by side, or one module to a line. */
enum class FaceArrangement { Columns, Rows };

class OnCardLayoutSource : public CardLayoutEditorSource {
public:
    /** The card under the editor now (one OnCardSurface can read); null once gone. */
    virtual juce::Component* findCard() const = 0;
    /** The card's id in the canvas glide. */
    virtual juce::uint32 glideKey() const = 0;
    /** The module's factory type name; empty for a face. */
    virtual juce::String moduleType() const { return {}; }
    virtual int contentWidthFor(const CardLayout& layout) const = 0;
    virtual int fittedWidthForLanes(int lanesWidth) const { return lanesWidth; }
    /** Writes between these two are one undo step. */
    virtual void beginGroupedWrite() {}
    virtual void endGroupedWrite() {}
    /** Cancel: puts the layout the session opened with back, as one more undo step when it differs. */
    virtual void restoreOpeningLayout() = 0;

    virtual std::optional<OnCardMacroKnob> macroKnob(const juce::String& key) const = 0;
    virtual bool setMacroKnob(const juce::String& key, const std::optional<juce::String>& name,
                              std::optional<bool> bipolar) = 0;

    /** False hides the bar's Preset and Apply to: what a face edits belongs to one macro. */
    virtual bool offersScopes() const { return true; }
    /** The Add control list, when the source builds its own; nullopt = the card body's hidden controls. */
    virtual std::optional<std::vector<AddableControl>> ownAddableControls() const { return std::nullopt; }
    /** The layout with `key` added, when the source builds its own; nullopt = the editor's rule for a module card. */
    virtual std::optional<CardLayout> layoutWithAdded(const juce::String& /*key*/) { return std::nullopt; }
    /** Adds what `key` names as a whole write of its own; nullopt when `key` is an ordinary control. */
    virtual std::optional<juce::String> addOwnControl(const juce::String& /*key*/) { return std::nullopt; }
    /** The module a face's control belongs to, spoken with it and part of its outline's id; empty for a module card. */
    virtual juce::String moduleOf(const juce::String& /*key*/) const { return {}; }

    /** The bar's Rows / Columns switch: there when the card has several modules' controls to group. */
    virtual bool offersArrangements() const { return false; }
    /** How the controls stand now; none after a hand arrangement. */
    virtual std::optional<FaceArrangement> arrangement() const { return std::nullopt; }
    /** The current layout's own controls grouped the `wanted` way. */
    virtual CardLayout arrangedAs(FaceArrangement /*wanted*/) const { return currentLayout(); }

    /** The bar's Header button: there for a folded macro's face, whose title strip has a look of its own. */
    virtual bool offersHeader() const { return false; }
    virtual MacroFaceHeader header() const;
    virtual void setHeader(const MacroFaceHeader& /*header*/) {}
    /** Whether "My knobs" and "Live wave" would have anything to show between the ports. */
    virtual bool headerKnobsAvailable() const { return false; }
    virtual bool headerWaveAvailable() const { return false; }
    /** Opens the colour picker for the card, pointing at `screenArea`. */
    virtual void pickColour(juce::Rectangle<int> /*screenArea*/) {}

    /** Done was chosen. */
    virtual void sessionDone() {}
    /** The editor is closing, by any way out. */
    virtual void sessionEnded() {}
    /** The card was rebuilt from outside (undo, redo): put back anything only the card was holding. */
    virtual void beforeResync() {}
};

} // namespace synth::ui
