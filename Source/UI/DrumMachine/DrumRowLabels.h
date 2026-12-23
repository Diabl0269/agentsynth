#pragma once

#include "DrumLanes.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <vector>

namespace synth::ui {

/** The drum machine's left column: a coloured dot, the drum's name and its Mute and Solo toggles, one row per lane,
 *  scrolled in step with the cells. The toggles and the name are real buttons so each is a Tab stop with a name; the
 *  name selects the row the lanes under the grid edit, and the selected one is drawn in the accent colour. */
class DrumRowLabels : public juce::Component {
public:
    DrumRowLabels() = default;

    struct Row {
        DrumLane lane;
        int top = 0;        ///< y of the row inside this component
        int height = 0;     ///< below the full row height while the row grows in or shrinks out
        float alpha = 1.0f; ///< below 1 while the row fades in or out
        bool muted = false;
        bool soloed = false;
        bool dimmed = false;   ///< silenced by another row's solo, or by its own mute
        bool selected = false; ///< the row the lanes under the grid show
        juce::String detail;   ///< ", length, 12 steps, swing 40%": what a screen reader adds to the name
    };

    /** Fired for a user toggle of a row's M or S. */
    std::function<void(int pitch, bool on)> onMuteToggled;
    std::function<void(int pitch, bool on)> onSoloToggled;
    /** Fired when a row's name is pressed (click, Space or an accessibility press). */
    std::function<void(int pitch)> onRowClicked;
    /** Fired for a right-click on a row's name, with the pointer's screen position. */
    std::function<void(int pitch, juce::Point<int> screenPoint)> onRowContextMenu;

    void setRows(std::vector<Row> rows);
    /** The row's toggle, or null when `pitch` has no row. */
    juce::Button* getMuteButton(int pitch) const;
    juce::Button* getSoloButton(int pitch) const;
    juce::Button* getNameButton(int pitch) const;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    struct Controls {
        std::unique_ptr<juce::TextButton> mute;
        std::unique_ptr<juce::TextButton> solo;
        std::unique_ptr<juce::Button> name;
    };

    Controls& controlsFor(const DrumLane& lane);
    static void nameToggles(Controls& controls, const juce::String& name);
    void applyThemeColours();
    void layoutControls();

    std::vector<Row> rows_;
    std::map<int, Controls> controls_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumRowLabels)
};

} // namespace synth::ui
