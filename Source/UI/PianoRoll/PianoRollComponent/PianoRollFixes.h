#pragma once

// PianoRollFixes: the piano roll's offered fixes. After Convert to MIDI or Fix clip the header buttons that can help
// the open clip light up; pointing at one previews its fix as dashed notes, a press uses it on the whole clip as one
// undo step. What is lit is always worked out from the clip as it is, so a used light goes, an undo brings it back and
// a count is never stale. The same fixes sit in the Functions menu at any time. Owned by PianoRollComponent, which
// tells it what changed; the maths is Timeline/ClipFixes.h. docs/timeline/clips.md#fix-clip. Message thread only.

#include "PianoRollComponent.h"
#include "Timeline/ClipFixes.h"
#include "UI/PianoRoll/Fixes/FixLights.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueBubble.h"

namespace synth::ui {

class PopoverSlot;
class SoundPreview;

class PianoRollFixes final : private juce::Timer {
public:
    using ButtonId = PianoRollComponent::HeaderButtonId;

    explicit PianoRollFixes(PianoRollComponent& roll);
    ~PianoRollFixes() override;

    /** The fixes of the Functions menu, by their row. Ids clear of midifn::menuItems' own. */
    enum Row { kCleanUpRow = 5000, kOctavesRow, kAmountRow, kOriginalRow };

    struct Offer {
        bool functionsOnly = false; // the notes are on the key and the grid already (converted snapped)
        bool sayIfNothing = false;  // the user asked for this (Fix clip), so "nothing to fix" is an answer
        bool focusFirst = false;    // asked with the keyboard: the keys go to the first lit button
    };
    /** Lights the buttons that would help the open clip, until another clip opens or the roll closes. */
    void offer(Offer offer);
    /** The open clip changed or closed: lights, dashes and note go at once. */
    void stop();
    /** The clip's notes, its take or its key changed. */
    void refresh();
    /** Cheap enough for every transport poll. */
    void songKeyMayHaveChanged();
    /** The pointer or the keyboard focus moved between header buttons. */
    void pointedAtChanged();

    bool isLit(ButtonId id) const;
    /** 0 plain to 1 lit, for painting. */
    float litAmount(ButtonId id) const;
    /** The same for the header's More button: the strongest light that has no room of its own. */
    float moreAmount() const;
    /** Uses the fix of a lit Quantise or Fit notes to key button; false when it is not lit (or another button). */
    bool press(ButtonId id);
    /** What a lit button says; empty while it is not lit. */
    juce::String tooltip(ButtonId id) const;

    void addMenuRows(juce::PopupMenu& menu);
    /** A lit button that has no room on the header, as a row of its More menu. */
    void addMoreRow(juce::PopupMenu& menu, ButtonId id, const juce::String& text, bool ticked,
                    std::function<void()> pick);
    /** True when `row` was one of ours. */
    bool pickMenuRow(int row);
    bool showAmountPanel();
    juce::Component* amountPanel() const;

    /** Hearing a change before it is made, for the panel that is open (this one's or the Groove panel). */
    SoundPreview& sound() const noexcept { return *sound_; }
    void closeAmountPanel();
    void beginSound(std::function<void(synth::TimelineDoc&)> edit);
    /** The saved Preview sound switch; setting it changes what an open panel plays at once. */
    bool isPreviewSoundOn() const;
    void setPreviewSoundOn(bool on);
    juce::String whySilent() const;

    /** What a key or chip had to have and did not: notes in the clip; notes and a chosen grid; notes and a key. */
    enum class Needs { Notes, Grid, Key };
    /** Shows a short note in the roll; `sayWhyNothingHappened` picks the words and is silent with no clip open. */
    void say(const juce::String& text);
    void sayWhyNothingHappened(Needs needs);

    void paintGhosts(juce::Graphics& g);
    void paintNote(juce::Graphics& g) { note_.paint(g); }
    juce::String noteText() const { return note_.isShown() ? note_.getText() : juce::String(); }
    juce::Rectangle<int> noteBounds() const { return note_.getBounds(); }
    FixLights& lights() noexcept { return lights_; }
    const FixLights& lights() const noexcept { return lights_; }

private:
    const synth::Clip* clip() const;
    std::optional<synth::MusicalScale> songKey() const;
    synth::clipfix::Plan planFor(const synth::clipfix::Fixes& fixes, double gridAmount = 1.0) const;
    bool perform(const synth::clipfix::Plan& plan);
    void preview(const synth::clipfix::Plan& plan);
    void rowIsHot(int row, bool hot);
    synth::clipfix::Plan planForRow(int row) const;
    synth::clipfix::Plan planForButton(ButtonId id) const;
    void refreshKeys(const synth::Clip& open);
    void focusFirstLit();
    void closePanels();
    void timerCallback() override; // one shot: the note fades

    PianoRollComponent& roll_;
    FixLights lights_;
    PointValueBubble note_;
    std::unique_ptr<PopoverSlot> amountPopover_;
    std::unique_ptr<SoundPreview> sound_;
    std::int64_t soundOnDoc_ = 0;    // TimelineDoc::getReplaceCount() when the open panel's preview began
    bool soundOnWithoutFile_ = true; // the switch while there is no settings file
    bool offering_ = false;
    bool functionsOnly_ = false;
    bool keysWanted_ = false; // the clip had no key at some point of this offer
    int quantiseCount_ = 0, keyCount_ = 0, cleanUpCount_ = 0, octavesCount_ = 0;
    double startDelayMs_ = 0.0;
    int hotRow_ = 0;
    std::optional<synth::MusicalScale> seenSongKey_;
};

} // namespace synth::ui
