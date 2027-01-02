#pragma once

// What ModuleComponent asks of the chrome a card draws above its body when the module plays an Instrument (the
// Sampler's SamplerChrome, the Drum Kit's DrumKitChrome). Message thread only for every member.

#include "Music/MusicalScale.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

class AppUndoManager;

namespace synth::ui {

class CardControlGestures;
class CardKnobSlider;

class InstrumentChrome {
public:
    struct Host {
        juce::Component* card = nullptr; ///< Parent of every component the chrome adds; outlives it.
        AppUndoManager* undo = nullptr;  ///< Null: instrument loads record no undo step.
        juce::AudioProcessorGraph* graph = nullptr;
        std::function<void()> kitChanged;           ///< Called when the loaded instrument changed (may be empty).
        std::function<bool()> drumMachineAvailable; ///< Drum Kit: does a track play it? (empty: no)
        std::function<bool()> clipsPlay;            ///< Drum Kit: does any track's MIDI reach it? (empty: no)
        std::function<bool()> drumSequencerCabled;  ///< Drum Kit: does a Drum Sequencer play it? (empty: no)
        std::function<void()> openDrumMachine;      ///< Drum Kit: the "Drum machine" button was pressed.
        std::function<void()> relayout;             ///< The chrome's height changed: lay the card out again.
        std::function<void(juce::AudioProcessorGraph::NodeID)> showNode; ///< Drum Kit: show a module on the canvas.
        /** Drum Kit: the card the canvas shows a module on (its folded macro's card when it sits in one), or null. */
        std::function<juce::Component*(juce::AudioProcessorGraph::NodeID)> cardShowing;
        /** Drum Kit: hiding the pad on `note` named `padName`; runs `proceed` now, or after a confirmation when its
         *  drum has hits in a clip (empty: no question). */
        std::function<void(int note, const juce::String& padName, std::function<void()> proceed)> confirmHidePad;
        /** Drum Kit: a picked-pad knob now drives `param`, so its right-click MIDI Learn targets that pad. */
        std::function<void(juce::Component& knob, juce::RangedAudioParameter* param)> rebindLearnable;
        /** Drum Kit: gives a picked-pad knob the card's ring, mod dot and cable gestures, once; `knob` outlives the
         * card's use. */
        std::function<void(CardKnobSlider& knob)> wireKnob;
        /** Registers a slider the chrome owns as a card control (cables, mod dot, MIDI Learn, menu, name);
         * `control` and `caption` outlive the card's use. */
        std::function<void(juce::Slider& control, CardControlGestures& gestures, juce::RangedAudioParameter& param,
                           juce::Label& caption)>
            addControl;
        /** Drum Kit and Sampler: a control moved (another pad shown, a handle dragged), and with it where its cables
         * end. */
        std::function<void()> cableEndsMove;
        /** Sampler: repaints `area` (card coords) of the card's live layer, keeping the card's cached picture. */
        std::function<void(juce::Rectangle<int>)> repaintLive;
        /** Sampler: called just before the handles leave or rejoin the wave, so their cables glide. */
        std::function<void()> cableEndsGlide;
        /** Drum Kit: true when the card-local point is on a parked cable's dot, which a press passes through the pad
         *  grid to the card to pick up. */
        std::function<bool(juce::Point<int> cardLocal)> isParkedCableDot;
        /** Drum Kit: the song key, which the pad Tune scale can follow (empty or nullopt: no key). */
        std::function<std::optional<synth::MusicalScale>()> songKey;
        /** The picker's "Get more sounds..." row: opens Settings on its Sound packs tab (empty: nothing happens). */
        std::function<void()> openSoundPacks;
        /** Drum Kit: the user's settings (colour favourites, the pad cable preference; empty or null: defaults). */
        std::function<juce::PropertiesFile*()> userSettings;
        /** Drum Kit: the colour of the note cable drawn from a pad to its instrument (empty: none is drawn). */
        std::function<juce::Colour()> noteCableColour;
    };

    virtual ~InstrumentChrome() = default;

    /** Places the chrome from `y` (the card's content origin) and returns the y below it. */
    virtual int layout(int y, int contentX, int contentW, int narrowX, int narrowW, bool apply) = 0;
    /** Places what the chrome shows between its own rows and the card's body controls (the Drum Kit's pads, so the
     * body's Out lane stays last) from `y`; returns the y below it. */
    virtual int layoutAfterChrome(int y, int /*contentX*/, int /*contentW*/, bool /*apply*/) { return y; }
    /** The card's gated tick. */
    virtual void poll() = 0;
    /** Re-reads the module (after a project's deferred loads landed). */
    virtual void refreshLoaded() = 0;
    /** Drum Kit: how opaque the picked pad's mod ring is now (it fades in over a pick); 1 for every other chrome. */
    virtual float padRingAlpha() const { return 1.0f; }
    /** Drum Kit: the ring of the pad parameter `paramId` that is fading out of its knob after a pick. */
    struct LeavingRing {
        juce::Slider* knob = nullptr;
        float alpha = 0.0f;
    };
    virtual std::optional<LeavingRing> leavingPadRing(const juce::String& /*paramId*/) const { return std::nullopt; }
    /** The button that opens the chrome's editor (the Sampler's instrument map, the Drum Kit's drum machine); null
     *  for a chrome or a mode that has none now. */
    virtual juce::Button* editorButton() { return nullptr; }
    /** Whether the chrome draws in the card's live layer now (the Sampler's grains). */
    virtual bool hasLivePicture() const { return false; }
    /** The live layer under the card's rings, in card coords. */
    virtual void paintLivePicture(juce::Graphics&) {}
    /** After the rings: what the live picture covered, back on top. */
    virtual void paintOverLivePicture(juce::Graphics&) {}
    /** The module is already freed: give up any parameter attachment without touching its parameters (leaks it). */
    virtual void releaseBindings() {}

    // ---- File drop and the Sampler's sample name: nothing for a chrome that has none ----
    virtual void refreshSampleLabel(const juce::String& /*fallbackMessage*/ = {}) {}
    virtual bool isInterestedInDrop(const juce::StringArray&) const { return false; }
    virtual void dragEntered(const juce::StringArray&) {}
    virtual void dragLeft() {}
    virtual bool dropFiles(const juce::StringArray&) { return false; }
    virtual void paintDropHint(juce::Graphics&, juce::Rectangle<int>) const {}
};

} // namespace synth::ui
