// EQSuggest.h -- Suggest in the EQ window (docs/layout/visualizers.md#suggesting-bands): the toolbar button, the dashed
// curve over the plot, the second toolbar row and what the hint line says about them. The window owns one when it was
// given a project to listen to.
#pragma once

#include "EQSuggestBar.h"
#include "EQSuggestButton.h"
#include "EQSuggestGhost.h"
#include "EQSuggestModel.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/ModuleViews/EQCurveComponent.h"

namespace synth::ui {

class EQCompare;
class EQHintLine;
struct EqHint;

class EQSuggest
    : private EQCurveComponent::Listener
    , private juce::Timer {
public:
    /** The second row and the space above it. */
    static constexpr int kBarRoom = EQSuggestBar::kHeight + 6;

    /** Adds the button and the row to `window`, which must hold `curve`, `hint` and `compare` and outlive this. */
    EQSuggest(juce::Component& window, EQCurveComponent& curve, EQHintLine& hint, EqCompareSource& source,
              const juce::String& eqUuid, EQCompare& compare);
    ~EQSuggest() override;

    void setUndoManager(const AppUndoManager* manager) { model_.setUndoManager(manager); }

    /** Lays the button at the left of `slot`; returns what is left of it. */
    juce::Rectangle<int> layOut(juce::Rectangle<int> slot);
    /** How much height the second row takes now: it slides in and out. */
    int barRoom() const;
    /** `bar` is as wide as the toolbar, its top where the row's top is now. */
    void layOutBar(juce::Rectangle<int> bar) { bar_.setBounds(bar); }
    /** barRoom() changed: lay the window out again. */
    std::function<void()> onBarRoomChanged;

    /** Escape stops listening or drops the suggestion; false when there is neither. */
    bool escape();
    void apply();

    EQSuggestModel& getModel() noexcept { return model_; }
    EQSuggestButton& getButton() noexcept { return button_; }
    EQSuggestBar& getBar() noexcept { return bar_; }
    const EQSuggestGhost& getGhost() const noexcept { return ghost_; }
    /** Tests: one step as if on screen, `ms` after the one before. */
    void stepForTest(double ms) { step(ms); }
    bool isRunningForTest() const { return isTimerRunning(); }

private:
    void eqCurveChanged() override;
    void timerCallback() override;
    void step(double dtMs);
    void run();
    void press();
    void modelChanged();
    void showBar(bool shown);
    void noteBlocked();
    void sayFor(EqHint hint, double ms);
    /** What the hint line says between passing hints: nothing of its own while idle. */
    EqHint restingHint() const;
    void rest();
    float usersDb(float hz) const;
    void reportState();

    juce::Component& window_;
    EQCurveComponent& curve_;
    EQHintLine& hint_;
    EQCompare& compare_;
    EQSuggestModel model_;
    EQSuggestButton button_;
    EQSuggestBar bar_;
    FadeVisibility barFade_{&bar_};
    EQSuggestGhost ghost_;
    EQSuggestModel::State shown_ = EQSuggestModel::State::Idle;
    bool dragging_ = false; // Amount follows the pointer; any other change of it eases
    double sayingMs_ = 0.0; // how long the passing hint still stands
    double lastTickMs_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQSuggest)
};

} // namespace synth::ui
