#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "UI/Layout/KeyField.h"
#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace synth {
class TransportService; // Source/Transport/TransportService.h
} // namespace synth

namespace synth::ui {

class KeyAuditioner; // Source/UI/Layout/KeyPicker/KeyAuditioner.h
class KeyPicker;     // Source/UI/Layout/KeyPicker/KeyPicker.h

/** The transport bar's Key field: shows the song key, opens the key picker, and sets the song key on the transport
 *  (one undo step, through the transport poll). Hovering a key in the picker plays its scale once up the octave,
 *  quietly: with the built-in default sound, or through the instrument track the picker's Preview sound combo chose
 *  (kept for the session). docs/timeline/song-key.md. */
class SongKeyField : public KeyField {
public:
    SongKeyField();
    ~SongKeyField() override;

    /** Non-owning; null makes the field show No key and picks do nothing. */
    void setTransport(synth::TransportService* transport) noexcept { transport_ = transport; }
    /** Where the user's own scales are read from; optional. */
    void setApplicationProperties(juce::ApplicationProperties* props);

    /** Message thread: re-reads the song key from the transport (the bar's 10 Hz poll). */
    void refreshFromTransport();

    /** How long each pitch class sounds in the song (Detect from notes); unset hides the button. */
    std::function<std::array<double, 12>()> pitchClassWeights;
    /** One instrument track the Preview sound combo offers. */
    struct PreviewTrack {
        synth::TrackId id;
        juce::String name;
    };
    /** The project's instrument tracks, in track order; unset = only the default sound is offered. */
    std::function<std::vector<PreviewTrack>()> previewTracks;
    /** Plays or ends one audition note on `track`. */
    std::function<void(synth::TrackId track, int pitch, int velocity, bool on)> auditionNote;
    /** A run through `track` starts (true) or ends (false): the app makes that track's sound audible past mute and
     * solo. Also used by the piano roll's Key picker, which plays through the open clip's track. */
    std::function<void(synth::TrackId track, bool running)> auditionMonitor;
    /** Fits the project's clips that follow the song key to `songKey` (one undo step, with its own message). Unset
     * hides the picker's Fit project to key button. */
    std::function<void(const MusicalScale& songKey)> fitProjectToKey;
    /** Launches the picker; unset = a CallOutBox from the field. Tests replace it to keep the picker in hand. */
    std::function<void(std::unique_ptr<juce::Component> picker, juce::Rectangle<int> screenArea)> pickerLauncher;

    /** While the field is folded away, where the picker grows from instead. */
    std::function<juce::Component*()> popupAnchor;
    /** Opens the key picker (the field's click, Space, Return, Down, and the Set song key command). */
    void openPicker();
    /** The open picker, or null. */
    KeyPicker* getOpenPicker() const noexcept;

    /** Starts (or restarts) playing `scale` once up the octave; ends any audition already sounding. */
    void startAudition(const MusicalScale& scale);
    /** Ends the audition, sending the note-off it still owes. */
    void stopAudition();
    bool isAuditioning() const noexcept;
    /** The default sound's player is `getAuditioner().playDefaultSound`; the app sets it. */
    KeyAuditioner& getAuditioner() noexcept { return *auditioner_; }
    /** The instrument track the next audition plays through; nullopt = the default sound. Held for the session, never
     *  saved; a track that is gone by the next audition falls back to the default sound. */
    void setPreviewTrack(std::optional<synth::TrackId> track) { previewTrack_ = track; }
    std::optional<synth::TrackId> getPreviewTrack() const noexcept { return previewTrack_; }
    /** Test seam: plays the next audition step at once. */
    void advanceAuditionForTest();

private:
    void pick(const std::optional<MusicalScale>& key);

    synth::TransportService* transport_ = nullptr;
    juce::ApplicationProperties* appProperties_ = nullptr;
    juce::Component::SafePointer<juce::Component> openPicker_;
    std::optional<synth::TrackId> previewTrack_;
    std::unique_ptr<KeyAuditioner> auditioner_;

    JUCE_DECLARE_NON_COPYABLE(SongKeyField)
};

} // namespace synth::ui
