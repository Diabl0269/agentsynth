// AudioClipEditorComponent: Reverse and Normalize on the selected part. The work is the clip lanes' own, done by the
// host; this hands it the pieces the part covers and the cut, so both land in one undo step. The part stays selected.

#include "AudioClipEditorComponent.h"

#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"

namespace synth::ui {

namespace {
const juce::KeyPress kKeepFallback('k', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
}

void AudioClipEditorComponent::processSelectedPart(SelectionEdit edit) {
    auto* d = doc();
    const auto part = selectedPart();
    auto& process = lane_.clipProcess();
    const auto handler = edit == SelectionEdit::Reverse ? process.onReversePart : process.onNormalizePart;
    if (d == nullptr || !part.has_value() || !handler)
        return;
    const auto span = span_; // the edit reaches refreshFromDoc, which may close the editor
    const auto song = lane_.songTempo();
    std::vector<synth::ClipId> inside;
    handler(audiospan::partsOf(*d, span, *part, song), [&] {
        inside = audiospan::cutAtEdges(*d, span, *part, song).value_or(std::vector<synth::ClipId>{});
        return inside;
    });
    if (isOpen() && !inside.empty())
        selectPiece(inside.front());
}

// The part keys with nothing selected: says what they need, so they never do nothing in silence.
bool AudioClipEditorComponent::sayPartNeeded(const juce::KeyPress& key) {
    if (!keyMatches(key, "timelineClipKeepSelection", kKeepFallback) &&
        !keyMatches(key, clipprocess::kReverseActionId, clipprocess::kReverseFallback) &&
        !keyMatches(key, clipprocess::kNormalizeActionId, clipprocess::kNormalizeFallback) &&
        !keyMatches(key, clipprocess::kNormalizeToActionId, {}))
        return false;
    if (onShowMessage)
        onShowMessage("Select a part of the audio first");
    return true;
}

void AudioClipEditorComponent::openNormalizeTo() {
    if (!canApplySelectionEdit(SelectionEdit::Normalize))
        return;
    lane_.clipProcess().openNormalizeTo(localAreaToGlobal(getLocalBounds().withSizeKeepingCentre(8, 8)), *this,
                                        [safe = juce::Component::SafePointer<AudioClipEditorComponent>(this)] {
                                            if (safe != nullptr)
                                                safe->applySelectionEdit(SelectionEdit::Normalize);
                                        });
}

bool AudioClipEditorComponent::handlePartProcessKey(const juce::KeyPress& key) {
    if (keyMatches(key, clipprocess::kReverseActionId, clipprocess::kReverseFallback)) {
        applySelectionEdit(SelectionEdit::Reverse);
        return true;
    }
    if (keyMatches(key, clipprocess::kNormalizeActionId, clipprocess::kNormalizeFallback)) {
        applySelectionEdit(SelectionEdit::Normalize);
        return true;
    }
    if (keyMatches(key, clipprocess::kNormalizeToActionId, {})) {
        openNormalizeTo();
        return true;
    }
    return false;
}

} // namespace synth::ui
