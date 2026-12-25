// AudioClipEditorComponent: Reverse and Normalize on the selected part. The work is the clip lanes' own, done by the
// host; this hands it the pieces the part covers and the cut, so both land in one undo step. The part stays selected.

#include "AudioClipEditorComponent.h"

#include "AudioClipEditorPartKeys.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"

namespace synth::ui {

void AudioClipEditorComponent::processSelectedPart(SelectionEdit edit) {
    auto* d = doc();
    const auto part = selectedPart();
    auto& process = lane_.clipProcess();
    const auto handler = edit == SelectionEdit::Reverse ? process.onReversePart : process.onNormalizePart;
    if (d == nullptr || !part.has_value() || !handler)
        return;
    const auto span = span_; // the edit reaches refreshFromDoc, which may close the editor
    const double spb = lane_.secondsPerBeat();
    std::vector<synth::ClipId> inside;
    handler(audiospan::partsOf(*d, span, *part, spb), [&] {
        inside = audiospan::cutAtEdges(*d, span, *part, spb);
        return inside;
    });
    if (isOpen() && !inside.empty())
        selectPiece(inside.front());
}

bool AudioClipEditorComponent::handlePartProcessKey(const juce::KeyPress& key) {
    if (keyMatches(key, audiopart::kReverseActionId, audiopart::kReverseFallback)) {
        applySelectionEdit(SelectionEdit::Reverse);
        return true;
    }
    if (keyMatches(key, audiopart::kNormalizeActionId, audiopart::kNormalizeFallback)) {
        applySelectionEdit(SelectionEdit::Normalize);
        return true;
    }
    return false;
}

} // namespace synth::ui
