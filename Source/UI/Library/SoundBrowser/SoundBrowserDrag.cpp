// SoundBrowserDrag.cpp -- a Sound row dragged out of the Sounds view: the payload, the drag image and the app-wide
// "a sound is being dragged" state that the drop targets outline themselves from.
#include "UI/Layout/DragChipImage.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Library/SoundBrowser/SoundBrowserComponent.h"
#include "UI/Library/SoundBrowser/SoundBrowserText.h"
#include "UI/Library/SoundBrowser/SoundDragPayload.h"
#include "UI/Library/SoundBrowser/SoundDragState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

// A small chip with the sound's name (Layout/DragChipImage.h).
juce::ScaledImage SoundBrowserComponent::makeSoundDragImage(const juce::String& name) const {
    return makeDragChipImage(*this, name);
}

bool SoundBrowserComponent::beginSoundDrag(int index) {
    if (index < 0 || index >= (int)rows_.size() || rows_[(size_t)index].kind != RowKind::Sound)
        return false;
    const auto& row = rows_[(size_t)index];
    const juce::File file(row.entry->path);
    // The container is the window's (MainComponent): it flies the image back to the row on its own when the drop is
    // not taken. allowDraggingToOtherJuceWindows: the canvas that takes the drop may be in a window of its own.
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        container->startDragging(makeSoundPayload(file.getFullPathName()), this,
                                 makeSoundDragImage(displayName(row.text)), true);
    soundDragging_ = true;
    showDragCursor(*this);
    SoundDragState::begin(file, row.entry->kind == synth::soundbrowser::SoundKind::Loop
                                    ? loopTargetFor(*row.entry)
                                    : synth::soundbrowser::LoopTarget{});
    return true;
}

void SoundBrowserComponent::mouseDrag(const juce::MouseEvent& e) {
    if (pressedSound_ < 0 || soundDragging_ || e.getDistanceFromDragStart() < kDragStartThresholdPx)
        return;
    const int row = pressedSound_;
    pressedSound_ = -1;
    if (!beginShapeDrag(row))
        beginSoundDrag(row);
}

// The container's drag image listens to the same release and drops after this returns; clearing the outlines first
// does not change what the drop sees.
void SoundBrowserComponent::mouseUp(const juce::MouseEvent&) {
    pressedSound_ = -1;
    if (!soundDragging_)
        return;
    soundDragging_ = false;
    endDragCursor(*this);
    SoundDragState::end();
}

} // namespace synth::ui
