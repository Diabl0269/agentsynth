// TimelineClipLaneMakeSound.cpp
//
// "Make a sound" as the clip lanes offer it (docs/timeline/take-comping.md#make-a-sound): the clip menu's item and the
// rebindable key. The lane area never sees the engine, so the clip and where it is on screen go to the host
// (onMakeSoundRequested), which flattens and opens the panel.

#include "TimelineClipLaneArea.h"

#include "ShortcutManager/ShortcutManager.h"

namespace synth::ui {

namespace {
constexpr const char* kMakeSoundAction = "timelineMakeSound";
const juce::KeyPress kMakeSoundFallback('m', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
} // namespace

// The key: the one clip the keyboard stands on (or the single selected one), when it is an audio clip.
bool TimelineClipLaneArea::makeSoundForKey(const juce::KeyPress& key) {
    if (!onMakeSoundRequested || doc_ == nullptr || !matchesClipAction(key, kMakeSoundAction, kMakeSoundFallback))
        return false;
    const auto id = keyboardVerbTarget();
    const auto* clip = id.isValid() ? doc_->getClip(id) : nullptr;
    if (clip == nullptr || clip->assetRef.isEmpty())
        return false;
    onMakeSoundRequested(id, localAreaToGlobal(getClipRect(id)));
    return true;
}

} // namespace synth::ui
