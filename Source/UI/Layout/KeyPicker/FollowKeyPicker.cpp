#include "UI/Layout/KeyPicker/FollowKeyPicker.h"
#include "Music/SongKey.h"
#include "UI/Layout/KeyPicker/KeyAuditioner.h"
#include "UI/Layout/KeyPicker/KeyPicker.h"
#include "UI/Layout/PopupHost.h"

namespace synth::ui {

FollowKeyPicker::FollowKeyPicker()
    : auditioner_(std::make_unique<KeyAuditioner>()) {}

FollowKeyPicker::~FollowKeyPicker() {
    if (auto* picker = getOpenPicker()) {
        picker->onPick = nullptr;
        picker->onFollow = nullptr;
    }
}

KeyPicker* FollowKeyPicker::getOpenPicker() const noexcept { return dynamic_cast<KeyPicker*>(open_.getComponent()); }

// The follow row is ticked while following; otherwise the own key is.
void FollowKeyPicker::open(juce::Component& anchor, State state) {
    if (open_ != nullptr)
        return;
    KeyPicker::Options options;
    options.showFollowRow = true;
    options.following = state.following;
    options.followDetail = state.songKey.has_value() ? keyDisplayName(*state.songKey) : juce::String("No key");
    options.current = state.following ? std::nullopt : state.ownKey;
    options.showNoKey = true;
    options.userScales = std::move(state.userScales);
    options.what = state.what;

    juce::WeakReference<FollowKeyPicker> self(this);
    auto picker = std::make_unique<KeyPicker>(std::move(options), [self](std::optional<MusicalScale> key) {
        if (self != nullptr && self->onPickOwn)
            self->onPickOwn(key);
    });
    picker->onFollow = [self] {
        if (self != nullptr && self->onFollow)
            self->onFollow();
    };
    auditioner_->wire(*picker);
    open_ = picker.get();
    const auto area = anchor.getScreenBounds();
    if (launcher)
        launcher(std::move(picker), area);
    else
        launchPopover(std::move(picker), area, &anchor, {.trigger = &anchor}); // Escape gives the keys back to it
}

} // namespace synth::ui
