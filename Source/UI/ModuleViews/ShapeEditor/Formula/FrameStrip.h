#pragma once

// FrameStrip.h -- a drawn wavetable's frames in a row, the one being drawn outlined, and a dashed + at the end. Click
// or arrows choose, a drag or Option+arrows move, Cmd+D copies, Delete removes, and a sound file dropped here adds its
// waves. It changes nothing itself: the owner answers each request with setFrames().
#include "BoxIconButton.h"
#include "FrameThumbs.h"
#include "UI/Layout/ReorderDrag/ReorderDragSession.h"

namespace synth::ui {

class FrameStrip final
    : public juce::Component
    , public juce::SettableTooltipClient
    , public juce::FileDragAndDropTarget {
public:
    static constexpr int kHeight = 54;

    FrameStrip();
    ~FrameStrip() override;

    /** Frames that stay glide to their new places. */
    void setFrames(std::vector<wavetable::FramePtr> frames, int selected);

    std::function<void(int frame)> onSelect;
    std::function<void(int from, int to)> onMove;
    std::function<void()> onDuplicate, onRemove;
    std::function<void(const juce::File&)> onDropSound;

    /** A frame's thumbnail as drawn now, in the strip. */
    juce::Rectangle<int> getFrameBounds(int frame) const;
    juce::String getAccessibilityValueText() const;
    juce::Viewport& getViewForTest() noexcept { return view_; }
    ReorderDragSession& getDragForTest();

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dropGlow_.setShown(true); }
    void fileDragExit(const juce::StringArray&) override { dropGlow_.setShown(false); }
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    class Content;

    static constexpr int kThumbWidth = 58, kGap = 6;
    static float restingStart(int index) { return (float)(index * (kThumbWidth + kGap)); }
    float drawnStart(int index) const;
    void placeAll();
    void showSelected();

    std::vector<wavetable::FramePtr> frames_;
    std::vector<float> starts_, from_;
    int selected_ = 0;
    bool dropping_ = false, pressing_ = false;
    FrameThumbs thumbs_;
    juce::Viewport view_;
    std::unique_ptr<Content> content_;
    BoxIconButton add_;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver slide_;
    FadeAmount dropGlow_{*this};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FrameStrip)
};

} // namespace synth::ui
