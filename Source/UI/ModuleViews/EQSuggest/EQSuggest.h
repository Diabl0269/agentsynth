// EQSuggest.h -- Suggest in the EQ window (docs/layout/visualizers.md#suggesting-bands): what the toolbar's button and
// row do for one EQ, the dashed curve over the plot and what the hint line says about them. The window's body owns one
// while the toolbar's controls are bound to it.
#pragma once

#include "EQSuggestControls.h"
#include "EQSuggestGhost.h"
#include "EQSuggestModel.h"
#include "UI/ModuleViews/EQCurveComponent.h"

namespace synth::ui {

class EQCompare;
class EQHintLine;
struct EqHint;

class EQSuggest
    : private EQCurveComponent::Listener
    , private juce::Timer {
public:
    /** `controls`, `curve`, `hint` and `compare` must outlive this; the controls are released when this goes. */
    EQSuggest(EQSuggestControls& controls, EQCurveComponent& curve, EQHintLine& hint, EqCompareSource& source,
              const juce::String& eqUuid, EQCompare& compare);
    ~EQSuggest() override;

    void setUndoManager(const AppUndoManager* manager) { model_.setUndoManager(manager); }

    /** While the song is scanned it stops listening and offers nothing new. */
    void setScanning(bool scanning);

    /** Escape stops listening or drops the suggestion; false when there is neither. */
    bool escape();
    void apply();

    EQSuggestModel& getModel() noexcept { return model_; }
    EQSuggestButton& getButton() noexcept { return controls_.button; }
    EQSuggestBar& getBar() noexcept { return controls_.bar; }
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
    void noteBlocked();
    void sayFor(EqHint hint, double ms);
    /** What the hint line says between passing hints: nothing of its own while idle. */
    EqHint restingHint() const;
    void rest();
    float usersDb(float hz) const;
    void reportState();

    EQSuggestControls& controls_;
    EQCurveComponent& curve_;
    EQHintLine& hint_;
    EQCompare& compare_;
    EQSuggestModel model_;
    EQSuggestGhost ghost_;
    EQSuggestModel::State shown_ = EQSuggestModel::State::Idle;
    bool dragging_ = false; // Amount follows the pointer; any other change of it eases
    double sayingMs_ = 0.0; // how long the passing hint still stands
    double lastTickMs_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQSuggest)
};

} // namespace synth::ui
