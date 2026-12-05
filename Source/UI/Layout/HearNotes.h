#pragma once

#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// HearNotes: the one global "Hear notes while editing" setting every note editor (piano roll, drum machine, step grid)
// gates its edit auditions on, and the lit toggle each of them shows. Only note-ons are gated, never note-offs.
// Message thread only.
namespace synth::ui {

inline constexpr const char* kHearNotesSettingsKey = "hearNotesWhileEditing";

/** The setting: on when nothing is saved (or `settings` is null). */
bool hearNotesEnabledIn(juce::PropertiesFile* settings);
void setHearNotesEnabledIn(juce::PropertiesFile* settings, bool enabled);

/** One editor's toggle and its pending note release. The toggle follows the setting wherever it is changed from. */
class HearNotes
    : private juce::ChangeListener
    , private juce::Timer {
public:
    explicit HearNotes(const juce::String& componentId);
    ~HearNotes() override;

    /** The speaker icon toggle; the editor adds, places and Tab-orders it. */
    juce::Button& button() noexcept { return *button_; }
    /** Reads and writes the setting here; null (the default) keeps it in the button alone, on at first. */
    void setSettings(juce::ApplicationProperties* settings);
    /** Whether an edit should sound its note now. */
    bool isOn() const;
    /** isOn, counted: an edit asks this once, just before it sounds its note. */
    bool shouldHear();
    /** How many edits have been told to sound (test mode reads it: a short note is gone before a poll). */
    int heardCount() const noexcept { return heard_; }

    /** Runs `release` once, about as long as a short note, for an edit with no button held to end it. */
    void releaseLater(std::function<void()> release);
    /** Forgets a pending release (the owner has just sent the note-off itself). */
    void cancelRelease();
    bool isReleasePending() const noexcept { return release_ != nullptr; }
    /** Test seam: runs the pending release now. */
    void flushReleaseForTest() { timerCallback(); }

private:
    juce::PropertiesFile* file() const;
    void sync();
    void changeListenerCallback(juce::ChangeBroadcaster*) override { sync(); }
    void timerCallback() override;

    std::unique_ptr<juce::Button> button_;
    juce::ApplicationProperties* settings_ = nullptr;
    juce::PropertiesFile* listened_ = nullptr;
    std::function<void()> release_;
    int heard_ = 0;
};

} // namespace synth::ui
