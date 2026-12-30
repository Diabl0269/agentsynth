// EQComparePopover.h -- the list the EQ window's Compare button opens: tick the tracks to draw behind the curve.
#pragma once

#include "EQCompareModel.h"
#include "UI/Layout/ArrowKeyNavigation.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/PopoverContent.h"
#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

class EQCompareRow;

/** Rows: the tracks playing at the same time, folders and buses, then every track; no limit on how many are ticked.
 *  It follows the project while it is open: a row that comes or goes fades, the others move, and the list keeps its
 *  focus. Up, Down, Home and End walk the rows, Return ticks one, Left unticks and Right ticks; Space stays the app's
 *  play and stop. */
class EQComparePopover
    : public juce::Component
    , public PopoverContent
    , private EQCompareModel::Listener
    , private juce::KeyListener {
public:
    explicit EQComparePopover(std::shared_ptr<EQCompareModel> model);
    ~EQComparePopover() override;

    static constexpr int kWidth = 250;
    static constexpr int kRowHeight = 24;
    static constexpr int kMostRowsShown = 13;
    static constexpr int kFewestRowsShown = 6;

    bool growsFromOpener() const override { return true; }
    /** Shows fewer rows (they scroll) to fit `height`; keeps its size when not even kFewestRowsShown would fit. */
    void fitRoomAbove(int height) override;
    void focusFirstRow();
    /** The rows top to bottom, the ones on their way out left out. */
    std::vector<EQCompareRow*> getRows() const;
    ArrowKeyNavigation& getArrowKeysForTest() noexcept { return arrows_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class List;
    void compareChanged() override;
    bool keyPressed(const juce::KeyPress& key, juce::Component* originating) override;
    using juce::Component::keyPressed;
    void rebuild(bool animate);
    int wantedHeight() const;
    int footHeight() const;
    void easeHeightTo(int height);

    std::shared_ptr<EQCompareModel> model_;
    int mostRows_ = kMostRowsShown;
    std::unique_ptr<List> list_;
    juce::Viewport viewport_;
    ScrollIntoViewOnFocus reveal_{viewport_};
    ArrowKeyNavigation arrows_{*this};
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver heightEase_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQComparePopover)
};

} // namespace synth::ui
