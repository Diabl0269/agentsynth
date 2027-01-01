// ClipFadeGainHandlesPreview.cpp
//
// The live sound of a handle drag. Each movement hands the drag's values to the document's mix preview
// (TimelineDoc::setClipMixPreview), which the app republishes to the audio thread through the one timeline publish
// path, so the change is heard while the pointer moves; no undo step is made until the release. Publishing rebuilds
// the whole snapshot, so it is throttled to once per kPreviewIntervalMs, with a trailing publish so a pointer that
// stops is heard at its last position.

#include "ClipFadeGainHandles.h"
#include "ClipFadeGainHandlesGlideState.h"

#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace synth::ui {

// Here, where both private parts are complete types. A drag still held when the surface goes ends with it, and its
// preview with it (the document outlives both surfaces).
ClipFadeGainHandles::~ClipFadeGainHandles() {
    if (active_ != Handle::None)
        endPreview();
}

void ClipFadeGainHandles::publishPreview() {
    if (host_.doc() == nullptr || active_ == Handle::None)
        return;
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastPublishMs_ >= kPreviewIntervalMs) {
        flushPreview();
        return;
    }
    if (previewTimer_ == nullptr)
        previewTimer_ = std::make_unique<PreviewTimer>(*this);
    if (!previewTimer_->isTimerRunning())
        previewTimer_->startTimer(std::max(1, (int)std::ceil(kPreviewIntervalMs - (now - lastPublishMs_))));
}

// Publishes the drag's values now (the trailing timer's call too); a no-op with no drag.
void ClipFadeGainHandles::flushPreview() {
    auto* doc = host_.doc();
    if (doc == nullptr || active_ == Handle::None)
        return;
    if (previewTimer_ != nullptr)
        previewTimer_->stopTimer();
    lastPublishMs_ = juce::Time::getMillisecondCounterHiRes();
    doc->setClipMixPreview(synth::ClipMixPreview{clip_, preview_.fadeInBeats, preview_.fadeOutBeats,
                                                 preview_.fadeInCurve, preview_.fadeOutCurve, preview_.gainDb});
}

// Ends the drag's preview: the stored values (just committed, or untouched) play again.
void ClipFadeGainHandles::endPreview() {
    if (previewTimer_ != nullptr)
        previewTimer_->stopTimer();
    if (auto* doc = host_.doc(); doc != nullptr && doc->getClipMixPreview().has_value())
        doc->setClipMixPreview(std::nullopt);
}

} // namespace synth::ui
