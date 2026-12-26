#pragma once

#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/IconLibrary.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

// The bar of buttons that grows out of a selected part of the audio clip editor; docs/timeline/clips.md "Selecting a
// part". It is built from a list of actions, so one more button is one more entry.
namespace synth::ui {

class ToolbarButton;

class AudioClipEditorStrip : public juce::Component {
public:
    struct Action {
        const char* componentID;
        juce::String label;
        synth::theme::Icon icon;
        std::function<juce::String()> tooltip; // read at each refresh, so a rebound key shows
        std::function<bool()> enabled;
        std::function<void()> run;
    };

    static constexpr int kHeight = 30;
    static constexpr int kSidePad = 5;
    static constexpr int kGap = 4;
    static constexpr float kCornerRadius = 9.0f;
    static constexpr int kFootGap = 6; // it stands on the lower part of the waveform, clear of the handles on top

    explicit AudioClipEditorStrip(std::vector<Action> actions);
    ~AudioClipEditorStrip() override;

    /** Rests centred on `anchor` near its foot, inside `room`; grows in unless it is already shown. Buttons lose their
     *  captions where `room` is too narrow for them. */
    void showAt(juce::Rectangle<int> anchor, juce::Rectangle<int> room);
    /** Shrinks back to where it last stood; it takes no clicks and no focus while it leaves. */
    void hide();
    /** Gone at once, for an owner that is itself going away. */
    void hideNow();
    /** False from the moment it starts to leave. */
    bool isShown() const noexcept { return shown_; }
    /** Re-reads every action's tooltip and whether it can run now. */
    void refresh();

    /** The buttons in order; empty while the strip is not shown, so they are no Tab stops then. */
    std::vector<juce::Component*> stops() const;
    ToolbarButton* buttonFor(const juce::String& componentID) const;
    std::function<void()> onFocusLeft; // the strip left with the keyboard on one of its buttons

    float scaleForTest() const noexcept { return frame_.scale; }
    bool isMovingForTest() const noexcept { return driver_.isRunning(); }
    void stepForTest(double ms) { driver_.stepForTest(ms); }
    void completeForTest() { driver_.completeForTest(); }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    int widthFor(bool captions) const;
    void setCaptions(bool shown);
    void play(popup_motion::Phase phase);
    void apply(popup_motion::Frame frame);

    std::vector<Action> actions_;
    std::vector<std::unique_ptr<ToolbarButton>> buttons_;
    bool shown_ = false;
    bool captions_ = true;
    popup_motion::Frame frame_{0.0f, 1.0f, {}};
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver driver_;
};

} // namespace synth::ui
