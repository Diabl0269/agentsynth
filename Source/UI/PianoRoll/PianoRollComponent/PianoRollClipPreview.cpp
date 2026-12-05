// PianoRollComponent: Play clip, the same control the drum machine has (UI/Layout/ClipLoopPreview.h).

#include "PianoRollComponent.h"

namespace synth::ui {

void PianoRollComponent::initClipLoop() {
    clipLoop_ = std::make_unique<ClipLoopPreview>(*this, *this, "pianoRollPlayClip");
    clipLoop_->clipRange = [this](double& start, double& end) {
        const auto* c = (doc_ != nullptr && clipId_.isValid()) ? doc_->getClip(clipId_) : nullptr;
        if (c == nullptr)
            return false;
        start = c->startBeat;
        end = c->startBeat + c->lengthBeats;
        return true;
    };
}

} // namespace synth::ui
