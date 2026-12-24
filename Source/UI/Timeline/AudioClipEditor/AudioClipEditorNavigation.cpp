// AudioClipEditorComponent: what moves the view (wheel, pinch, zoom keys, following the playhead, a fade drag held at
// an edge), over AudioClipEditorViewport.

#include "AudioClipEditorComponent.h"

#include "AudioClipEditorViewport.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include <cmath>

namespace synth::ui {

void AudioClipEditorComponent::wireViewport() {
    AudioClipEditorViewport::Host host;
    host.span = [this] { return BeatSpan{span_.start, span_.end}; };
    host.selection = [this]() -> std::optional<BeatSpan> {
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

// A fade drag held at the left or right edge scrolls the audio under it; the gain drag is up and down and never does.
void AudioClipEditorComponent::trackFadeDrag(const juce::MouseEvent& e) {
    edgeScroll_->press(e.getMouseDownPosition());
    edgeScroll_->track(handles_->isDraggingFade(), e.getPosition(), getLocalBounds().withTrimmedTop(canvasTop()));
}

void AudioClipEditorComponent::edgeScrollTick() {
    if (!handles_->isDraggingFade()) {
        stopEdgeScroll();
        return;
    }
    const double step = edgeScroll_->horizontalStepPx();
    if (step == 0.0)
        return;
    viewport_->scrollPixels(step);
    handles_->dragTo(edgeScroll_->pointer());
}

void AudioClipEditorComponent::stopEdgeScroll() { edgeScroll_->stop(); }
void AudioClipEditorComponent::tickEdgeScrollForTest() { edgeScroll_->frameForTest(); }
bool AudioClipEditorComponent::isEdgeScrollRunningForTest() const noexcept { return edgeScroll_->isRunning(); }

} // namespace synth::ui
