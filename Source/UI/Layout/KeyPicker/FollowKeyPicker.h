#pragma once

#include "Music/MusicalScale.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class KeyAuditioner; // KeyAuditioner.h
class KeyPicker;     // KeyPicker.h

/** The key picker of something that follows the song key or has its own key: a Follow song key row on top, then every
 *  key. One is open at a time, and hovering a key plays its scale. A control that opens one owns this.
 *  docs/timeline/song-key.md#following-the-song-key. */
class FollowKeyPicker {
public:
    /** What the picker shows as chosen when it opens. */
    struct State {
        bool following = true;
        std::optional<MusicalScale> songKey; ///< nullopt = No key.
        std::optional<MusicalScale> ownKey;  ///< nullopt = no scale.
        std::vector<UserScale> userScales;   ///< Offered as "Your scales".
        juce::String what{"Key"};            ///< The picker's heading.
    };

    FollowKeyPicker();
    ~FollowKeyPicker();

    /** An own key was picked (nullopt = No scale). */
    std::function<void(std::optional<MusicalScale>)> onPickOwn;
    /** Follow song key was chosen. */
    std::function<void()> onFollow;
    /** Launches the picker; unset = a popover pointing at the anchor. Tests replace it to keep the picker in hand. */
    std::function<void(std::unique_ptr<juce::Component> picker, juce::Rectangle<int> screenArea)> launcher;

    /** Opens the picker at `anchor`; nothing while one is open. */
    void open(juce::Component& anchor, State state);
    /** The open picker, or null. */
    KeyPicker* getOpenPicker() const noexcept;
    KeyAuditioner& getAuditioner() noexcept { return *auditioner_; }

private:
    std::unique_ptr<KeyAuditioner> auditioner_;
    juce::Component::SafePointer<juce::Component> open_;

    JUCE_DECLARE_NON_COPYABLE(FollowKeyPicker)
    JUCE_DECLARE_WEAK_REFERENCEABLE(FollowKeyPicker)
};

} // namespace synth::ui
