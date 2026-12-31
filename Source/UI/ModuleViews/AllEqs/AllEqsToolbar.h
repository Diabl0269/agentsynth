// AllEqsToolbar.h -- the strip along the top of the All EQs window (docs/layout/visualizers.md#the-all-eqs-window). Its
// controls outlive the body: the shell binds them to each new one.
#pragma once

#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Layout/SidePane/SidePane.h"
#include "UI/Layout/SidePane/SidePaneToggleButton.h"
#include "UI/ModuleViews/EQScan/EqScanButton.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

struct EQSuggestControls;

/** Track list, then at the right end the spectrum toggle, Scan song and Suggest. Narrower than kCaptionFrom
 *  the buttons show their icons alone. */
class AllEqsToolbar : public juce::Component {
public:
    explicit AllEqsToolbar(SidePane& list);
    ~AllEqsToolbar() override;

    SidePaneToggleButton& getListButton() noexcept { return listButton_; }
    CardIconToggle& getSpectrumToggle() noexcept { return spectrum_; }
    EqScanButton& getScanButton() noexcept { return scan_; }
    void showScan(const EqScanButtonLook& look);
    /** Its button is a child of this; its row is for the owner to add, under this. */
    EQSuggestControls& getSuggestControls() noexcept { return *suggest_; }

    void resized() override;
    void paint(juce::Graphics& g) override;

    static constexpr int kHeight = 32;
    static constexpr int kCaptionFrom = 500;
    static constexpr int kPad = 8;

private:
    /** Return presses it; Space goes on to the app, as from every control of a tool window. */
    struct ListButton : SidePaneToggleButton {
        bool keyPressed(const juce::KeyPress& key) override { return ToolbarButton::keyPressed(key); }
    };
    ListButton listButton_;
    CardIconToggle spectrum_;
    EqScanButton scan_;
    std::unique_ptr<EQSuggestControls> suggest_;
    juce::Rectangle<int> separator_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsToolbar)
};

} // namespace synth::ui
