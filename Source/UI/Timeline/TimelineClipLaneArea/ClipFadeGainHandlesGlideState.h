// ClipFadeGainHandlesGlideState.h -- what ClipFadeGainHandles keeps for the undo and redo glide (see
// ClipFadeGainHandlesGlide.cpp); a private header of the two units that build or drop it.
#pragma once

#include "ClipFadeGainHandles.h"
#include "UI/Layout/KeyGlide/KeyedLevelsTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"

namespace synth::ui {

struct ClipFadeGainHandles::GlideState {
    explicit GlideState(juce::Component& owner)
        : tween(owner) {}
    KeyedLevelsTween tween;
    RestoreWatch watch;
    AppUndoManager* undo = nullptr;
    std::map<std::int64_t, Values> seen; // each audio clip's stored values at the last sync
};

} // namespace synth::ui
