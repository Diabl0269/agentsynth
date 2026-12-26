// AudioClipEditorComponent: what moves the view (wheel, pinch, zoom keys, following the playhead, a fade or selection
// drag held at an edge), over AudioClipEditorViewport.

#include "AudioClipEditorComponent.h"

#include "AudioClipEditorSelection.h"
#include "AudioClipEditorViewport.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include <cmath>

namespace synth::ui {

void AudioClipEditorComponent::wireViewport() {
    AudioClipEditorViewport::Host host;
    host.span = [this] { return BeatSpan{span_.start, span_.end}; };
    host.selection = [this]() -> std::optional<BeatSpan> {
        if (const auto part = selectedPart())
            return BeatSpan{part->start, part->end};
        const auto* c = clip();
        if (c == nullptr)
            return std::nullopt;
        return BeatSpan{c->startBeat, c->startBeat + c->lengthBeats};
    };
    host.leftPx = [] { return kGutter; };
    host.fitWidthPx = [this] { return std::max(1, getWidth() - kGutter - kRightPad); };
    host.transport = [this] { return transport_; };
    host.changed = [this] {
        dropStaleSplitPreview();
        selection_->relayout();
        repaint();
        if (onHorizontalViewChanged)
            onHorizontalViewChanged();
    };
    viewport_ = std::make_unique<AudioClipEditorViewport>(*this, view_, std::move(host));
    viewport_->say = [this](const juce::String& text) {
        if (onShowMessage)
            onShowMessage(text);
    };
    edgeScroll_ = std::make_shared<EdgeScrollTimer>(*this);
    edgeScroll_->onTick = [this] { edgeScrollTick(); };
}

void AudioClipEditorComponent::zoomHorizontal(double factor) {
    if (isOpen())
        viewport_->zoomStep(factor);
}

void AudioClipEditorComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (isOpen())
        viewport_->wheel(*this, e, wheel);
}

void AudioClipEditorComponent::mouseMagnify(const juce::MouseEvent& e, float scaleFactor) {
    if (isOpen())
        viewport_->magnify(e, scaleFactor);
}

// A fade or a selection held at the left or right edge scrolls the audio under it; the gain drag is up and down and
// never does.
bool AudioClipEditorComponent::dragScrolls() const { return handles_->isDraggingFade() || selection_->isDragging(); }

void AudioClipEditorComponent::trackEdgeDrag(const juce::MouseEvent& e) {
    edgeScroll_->press(e.getMouseDownPosition());
    edgeScroll_->track(dragScrolls(), e.getPosition(), getLocalBounds().withTrimmedTop(canvasTop()));
}

void AudioClipEditorComponent::edgeScrollTick() {
    if (!dragScrolls()) {
        stopEdgeScroll();
        return;
    }
    const double step = edgeScroll_->horizontalStepPx();
    if (step == 0.0)
        return;
    viewport_->scrollPixels(step);
    if (selection_->isDragging())
        selection_->dragTo(selectionBeatAtX(edgeScroll_->pointer().x));
    else
        handles_->dragTo(edgeScroll_->pointer());
}

void AudioClipEditorComponent::stopEdgeScroll() { edgeScroll_->stop(); }
void AudioClipEditorComponent::tickEdgeScrollForTest() { edgeScroll_->frameForTest(); }
bool AudioClipEditorComponent::isEdgeScrollRunningForTest() const noexcept { return edgeScroll_->isRunning(); }

} // namespace synth::ui
