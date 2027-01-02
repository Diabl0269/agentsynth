// EQCompareLayer.h -- Compare on the EQ window's plot (docs/layout/visualizers.md#comparing-with-other-tracks): it
// listens while it can be seen, draws the compared channels behind the curve, and lays the clash labels and their tip
// over it.
#pragma once

#include "EQCompareLook.h"
#include "EQCompareModel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>

class EQCurveComponent;

namespace synth::ui {

class EQClashLabel;
class EQClashTip;

/** Sits exactly on the curve. Only its labels take the mouse; everything else goes through to the curve. A label is a
 *  Tab stop: Left and Right step between labels, Return (or a double-click) adds a band at its clash, Escape and every
 *  other key go on to the window. */
class EQCompareLayer
    : public juce::Component
    , private EQCompareModel::Listener
    , private juce::Timer {
public:
    /** `curve` must outlive this. */
    EQCompareLayer(EQCurveComponent& curve, std::shared_ptr<EQCompareModel> model);
    ~EQCompareLayer() override;

    /** Off: no clash is named on the plot; the red ranges and their tip stay. On until told otherwise. */
    void setNamesClashes(bool named) { namesClashes_ = named; }

    /** True stands still and listens to nothing: what the channels play now is not what the user hears. */
    void setPaused(bool paused) { paused_ = paused; }

    void resized() override;
    void visibilityChanged() override { follow(); }
    void parentHierarchyChanged() override { follow(); }
    // The curve's pointer: it reaches the red ranges, which lie behind the curve.
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;

    /** The centres of more dots a label must not cover, in this component's coordinates. Optional. */
    std::function<std::vector<juce::Point<float>>()> moreDots;

    /** Tests: one step as if on screen, `ms` after the one before. */
    void stepForTest(double ms);

    /** How far one timer tick moves the eases. A stall (an undo rebuilding the graph) counts as one short step, so what
        it brought back still fades in. */
    static double tickMs(double sinceLastMs) { return juce::jlimit(0.0, 2000.0 / 60.0, sinceLastMs); }
    bool isRunningForTest() const { return isTimerRunning(); }
    const EQCompareLook& getLook() const noexcept { return look_; }
    /** The labels on show, left to right. */
    std::vector<EQClashLabel*> getLabels() const;
    EQClashTip& getTip() const noexcept { return *tip_; }

private:
    friend class EQClashLabel;
    struct Shown;
    struct Target {
        std::vector<juce::String> ids;
        float lowHz = 0.0f, highHz = 0.0f;
        bool byKeyboard = false;
        juce::Rectangle<float> at; // the tip points at it
    };

    void compareChanged() override;
    void timerCallback() override;
    void follow();
    bool canBeSeen() const;
    void step(double dtMs, bool animate);
    void readClashes();
    std::vector<EQCompareLook::Channel> comparedChannels() const;
    juce::StringArray namesOf(const std::vector<juce::String>& ids) const;
    std::vector<juce::Rectangle<float>> obstacles() const;
    void stepLabels(double dtMs, bool animate);
    void placeLabel(Shown& shown);
    /** The curve's view moved: each label goes with its frequency. */
    void followView();
    void retire(std::int64_t key);
    void moveFocusFrom(EQClashLabel& leaving);
    std::optional<Target> target() const;
    void updateTip(const std::optional<Target>& hot);
    // What a label asks for.
    void stepFocus(const EQClashLabel& from, int direction);
    void addBandAt(float frequencyHz);

    EQCurveComponent& curve_;
    std::shared_ptr<EQCompareModel> model_;
    EQCompareLook look_;
    std::vector<CompareClashGroup> clashes_; // drawn red
    std::vector<CompareClashGroup> named_;   // of those, the ones both channels still sound in: these earn a label
    bool heard_ = false;                     // any channel sounds in the newest frame
    double silentMs_ = 0.0;                  // since one did
    CompareLabels labels_;
    std::map<std::int64_t, std::unique_ptr<Shown>> shown_;
    std::vector<std::unique_ptr<Shown>> leaving_;
    std::unique_ptr<EQClashTip> tip_;
    std::optional<juce::Point<float>> pointer_; // over the curve and on no dot; in this component's coordinates
    double restingMs_ = 0.0;                    // how long the pointer has been still
    double lastTickMs_ = 0.0;
    bool paused_ = false;
    bool stepping_ = false;
    bool namesClashes_ = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQCompareLayer)
};

} // namespace synth::ui
