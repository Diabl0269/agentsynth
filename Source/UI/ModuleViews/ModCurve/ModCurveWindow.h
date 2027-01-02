#pragma once

// The enlarged curve editor: a resizable window titled "Curve: <source> to <destination>" with the big editor, the
// preset chips, a hint, a Snap button with its mode picker, a Grid label with its box, Reset and Done. It edits the
// same curve as the small box.

#include "ModCurveEditorView.h"
#include "ModCurvePresetStore.h"
#include "UI/Chrome/ToolbarButton/SnapModeButton.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/Layout/PointEditing/PointZoomBar.h"
#include <functional>
#include <memory>

namespace synth::ui {

class ModReadoutTrigger;

class ModCurveWindowContent final : public juce::Component {
public:
    /** The smallest size the window can be dragged to: every row of the bottom strip still fits. */
    static constexpr int kMinWidth = 520;
    static constexpr int kMinHeight = 300;

    explicit ModCurveWindowContent(std::shared_ptr<ModCurveEditTarget> target);
    ~ModCurveWindowContent() override;
    /** "What this cable moves" beside Reset; null for a Macros knob, which has no cable of its own. */
    ModReadoutTrigger* readoutButton() noexcept { return readoutButton_.get(); }

    ModCurveEditorView& view() noexcept { return view_; }
    juce::TextButton& presetChip(int index) { return *chips_.at((size_t)index); }
    juce::TextButton& resetButton() noexcept { return resetButton_; }
    juce::TextButton& doneButton() noexcept { return doneButton_; }
    SnapToggleButton& snapButton() noexcept { return snapButton_; }
    /** The picker beside Snap: which directions Snap works in. The mode is a user setting, the same in every window. */
    SnapModeButton& snapModeButton() noexcept { return snapModeButton_; }
    /** Restores the remembered Snap mode and keeps it from now on; nullptr keeps it in memory only. */
    void setApplicationProperties(juce::ApplicationProperties* props);
    NoteLengthBox& gridBox() noexcept { return gridBox_; }
    juce::Label& gridLabel() noexcept { return gridLabel_; }
    /** The cells across the input and output range a Grid box item stands for ("1/8" is 8). */
    static int gridDivisions(const juce::String& itemText);
    juce::String windowTitle() const { return target_->title(); }
    static juce::String hintText();
    /** What the hint line shows now: the hint, or for a moment what the Snap key just did. */
    juce::String shownHint() const { return messagePending_ ? snapMessage_ : hintText(); }
    /** How strongly each text of the hint line is drawn now (0 to 1); the three always add to 1 where they overlap. */
    struct HintAlphas {
        float hint = 1.0f;     ///< the hint
        float message = 0.0f;  ///< the Snap key's message
        float previous = 0.0f; ///< the message it replaced, while that one fades out
    };
    HintAlphas hintAlphas() const;
    /** Tests: the end of the message's time on screen (the 1.8 s timer's effect). */
    void endSnapMessageForTest() { endSnapMessage(); }
    /** The window's Snap key, looked up through the anchor the window was opened from. */
    WindowSnapKey& snapKey() noexcept { return snapKey_; }
    void focusFirstControl();
    /** Puts the bound key in the Snap button's tooltip; again once the anchor is known. */
    void refreshSnapTooltip();
    /** The thin bar under the curve while it is zoomed in. */
    PointZoomBar& zoomBar() noexcept { return zoomBar_; }
    /** The Snap key's effect: flips Snap as the button does, moves the grid, and says "Snap on" / "Snap off". */
    void flipSnapFromKey();

    /** Runs for Done, Escape, or a vanished attenuverter; the default closes the hosting window. */
    std::function<void()> onClose;
    /** Offered every key the window does not use, so the app's shortcuts still work from it. */
    std::function<bool(const juce::KeyPress&)> onAppShortcut;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void close();
    void useCurve(const synth::ModCurve& curve);
    void syncChips();
    void applyGrid();
    std::shared_ptr<ModCurveEditTarget> target_;
    ModCurveEditorView view_;
    PointZoomBar zoomBar_; ///< After view_, whose curve it follows.
    std::vector<ModCurvePresetStore::Entry> builtIns_;
    std::vector<std::unique_ptr<juce::TextButton>> chips_;
    juce::TextButton resetButton_{"Reset"};
    juce::TextButton doneButton_{"Done"};
    std::unique_ptr<ModReadoutTrigger> readoutButton_;
    SnapToggleButton snapButton_;
    SnapModeButton snapModeButton_{"modCurveSnapMode", "modCurveSnapMode"};
    WindowSnapKey snapKey_;
    void endSnapMessage();
    void drawHintText(juce::Graphics& g, const juce::String& text, float alpha) const;
    juce::Rectangle<int> hintArea() const;
    juce::String snapMessage_;     ///< The newest message; kept while it fades out after it has cleared.
    juce::String previousMessage_; ///< The message the newest one replaced, drawn only while it fades out.
    bool messagePending_ = false;  ///< True from a Snap key press until its message clears.
    int snapMessageSerial_ = 0;
    FadeAmount messageFade_{*this}; ///< The messages against the hint.
    FadeAmount swapFade_{*this};    ///< The newest message against the one it replaced.
    juce::Label gridLabel_;
    NoteLengthBox gridBox_;
    std::shared_ptr<void> changeHandle_;
    std::shared_ptr<void> restoreHandle_;
};

namespace test_hooks {
/** When set, openModCurveWindow hands its content here instead of opening a window. */
std::function<void(std::unique_ptr<ModCurveWindowContent>)>& modCurveWindowHookForTest();
} // namespace test_hooks

/** Opens the enlarged editor, growing out of `anchor`. Null when a test hook took the content. */
/** `openedBy` (may be null): the card control the curve belongs to, which the window stays marked with. */
juce::DialogWindow* openModCurveWindow(std::shared_ptr<ModCurveEditTarget> target, juce::Component* anchor,
                                       juce::Component* openedBy = nullptr);

} // namespace synth::ui
