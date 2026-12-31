// PianoRollComponent -- the test-mode probe: a hidden child that answers getState with the roll's own zoom. The class
// is declared in PianoRollComponent.h.

#include "PianoRollComponent.h"
#include "PianoRollFixes.h"
#include "PianoRollGrooveState.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/HearNotes.h"
#include "UI/PianoRoll/SoundPreview.h"
#include "UI/Timeline/SectionLimitHint.h"

namespace synth::ui {

namespace {

// A child that only answers test-mode getState, so the roll's own header stays out of TestModeStateSource.h.
class ZoomProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit ZoomProbe(const PianoRollComponent& roll)
        : roll_(roll) {
        setComponentID("pianoRollZoomState");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    // `pixelsPerBeat` and `pixelsPerSemitone`: the roll's zoom on both axes. `selectedNotes`: how many notes are
    // selected; `focusedNote`: whether one note holds the focus; `noteStarts`: the open clip's note starts in beats,
    // comma-separated, to 3 decimals.
    // `limitHint`: the section-limit text beside the pointer, empty when hidden. `clipLoop`: Play clip's button is lit;
    // `trying`: whether a panel's change is what plays now; `ghostStarts`: where the Groove panel's outlines land.
    // `clipLoopRunning`: the track's module runs the loop; `clipLoopWaiting`: it starts once the song has stopped.
    void addTestModeState(juce::DynamicObject& into) const override {
        const auto& loop = roll_.getClipLoop();
        into.setProperty("clipLoop", loop.isPlaying());
        into.setProperty("clipLoopRunning", loop.isLoopRunning());
        into.setProperty("clipLoopWaiting", loop.isWaitingForSongStop());
        into.setProperty("heard", roll_.getHearNotesCount());
        into.setProperty("limitHint", roll_.getLimitHint().getShownText());
        into.setProperty("pixelsPerBeat", roll_.getPixelsPerBeat());
        into.setProperty("pixelsPerSemitone", roll_.getPixelsPerSemitone());
        into.setProperty("selectedNotes", roll_.getSelectedNoteCount());
        into.setProperty("focusedNote", roll_.getFocusedNote().isValid());
        into.setProperty("noteStarts", roll_.getNoteStartsText());
        into.setProperty("trying", roll_.getFixes().sound().isHeard());
        juce::StringArray ghosts;
        if (const auto* groove = roll_.getGrooveStateForTest())
            for (const auto& [id, start] : groove->moves)
                ghosts.add(juce::String(start, 3));
        into.setProperty("ghostStarts", ghosts.joinIntoString(","));
        addNoteLists(into);
        addFixes(into);
    }

private:
    // `noteLengths` (beats, 3 decimals), `notePitches` and `noteVelocities`: the open clip's notes in start order,
    // comma-separated, like `noteStarts`.
    void addNoteLists(juce::DynamicObject& into) const {
        juce::StringArray lengths, pitches, velocities;
        const auto* doc = roll_.getTimelineDoc();
        if (const auto* clip =
                doc != nullptr && roll_.getClipId().isValid() ? doc->getClip(roll_.getClipId()) : nullptr)
            for (const auto& note : clip->notes) {
                lengths.add(juce::String(note.lengthBeats, 3));
                pitches.add(juce::String(note.pitch));
                velocities.add(juce::String(note.velocity));
            }
        into.setProperty("noteLengths", lengths.joinIntoString(","));
        into.setProperty("notePitches", pitches.joinIntoString(","));
        into.setProperty("noteVelocities", velocities.joinIntoString(","));
    }

    // `litFixes`: the header buttons lit as suggested ("quantise,fit,functions,scale"); `fixGhosts`: the pitches of the
    // dashed notes a pointed-at fix shows; `fixNote`: the line under Functions; `fixTip`: what a lit Fit notes to key
    // says; `fittingKeysShown`: the Scale panel lists the keys that fit.
    void addFixes(juce::DynamicObject& into) const {
        using Id = PianoRollComponent::HeaderButtonId;
        const auto& fixes = roll_.getFixes();
        juce::StringArray lit, ghosts;
        for (const auto& [id, name] : {std::pair{Id::Quantise, "quantise"}, std::pair{Id::QuantisePitches, "fit"},
                                       std::pair{Id::Functions, "functions"}, std::pair{Id::Scale, "scale"}})
            if (fixes.isLit(id))
                lit.add(name);
        for (const auto& ghost : fixes.lights().ghosts())
            ghosts.add(juce::String(ghost.pitch) + (ghost.goes ? "x" : ""));
        into.setProperty("litFixes", lit.joinIntoString(","));
        into.setProperty("fixGhosts", ghosts.joinIntoString(","));
        into.setProperty("fixNote", fixes.noteText());
        into.setProperty("fixTip", fixes.tooltip(Id::QuantisePitches));
        into.setProperty("fittingKeysShown", roll_.getScaleAssistPanel().areFittingKeysShown());
    }

    const PianoRollComponent& roll_;
};

} // namespace

void PianoRollComponent::addTestModeProbe() {
    testModeProbe_ = std::make_unique<ZoomProbe>(*this);
    testModeProbe_->setBounds(0, 0, 1, 1);
    addAndMakeVisible(*testModeProbe_);
}

} // namespace synth::ui
