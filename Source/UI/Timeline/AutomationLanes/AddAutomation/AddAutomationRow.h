#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

// The "+ Add automation..." row that closes a track's lane rows in the header column (the Unassigned
// section's too); once the track has a lane it shrinks to a "+" in the gutter beside the last lane's header. It is how
// a person puts a lane on a track from the timeline itself, without going to the graph to right-click a knob: pressing
// it asks the panel for the track's parameter picker.
//
// A real Tab stop so the keyboard path exists: Return and Space press it in the same event (juce::Button
// posts its own Return click to the message queue and has no Space handling), the accent focus ring shows
// on it, and its screen-reader name and tooltip say whose lane it adds. A click does not take keyboard
// focus off the clips, whose Cmd+X/C/V the app routes by where real focus sits. Holds no track state:
// the panel gives it the track's id and current name.
class AddAutomationRow : public juce::Button {
public:
    static constexpr int kBaseHeight = 24;  // px at 100% row zoom; scaled like a lane row
    static constexpr int kCompactSize = 14; // px square of the "+" once the track has a lane

    explicit AddAutomationRow(synth::TrackId track);

    synth::TrackId getTrackId() const noexcept { return track_; }

    /** Places the button, as a whole row or, once the track has a lane, as just a "+" in the empty gutter left of that
     *  lane header's colour stripe. A change between the two cross-fades: the old look fades out where it stood. */
    void placeAs(bool compact, juce::Rectangle<int> bounds);
    bool isCrossFading() const noexcept { return oldLook_ != nullptr && oldLookFade_->isFading(); }
    bool isCompact() const noexcept { return compact_; }

    /** Re-words the name and tooltip for the track's current name. */
    void setTrackName(const juce::String& trackName);

    /** The row was pressed (click, Return or Space); the panel opens the picker anchored on it. */
    std::function<void(synth::TrackId)> onAddRequested;

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void paintCompact(juce::Graphics& g, bool highlighted);

    synth::TrackId track_;
    bool compact_ = false;
    // The look being left, a picture beside this button in its parent; the fade goes first on destruction.
    std::unique_ptr<juce::ImageComponent> oldLook_;
    std::unique_ptr<FadeVisibility> oldLookFade_;
};

} // namespace synth::ui
