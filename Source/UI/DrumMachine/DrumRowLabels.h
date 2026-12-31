#pragma once

#include "DrumLanes.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class HitLights; // UI/Layout/HitLight.h

/** The drum machine's left column: a coloured dot, the drum's name and its Mute and Solo toggles, one row per lane,
 *  scrolled in step with the cells. The toggles and the name are real buttons so each is a Tab stop with a name; the
 *  name selects the row the lanes under the grid edit, and the selected one is drawn in the accent colour. */
class DrumRowLabels : public juce::Component {
public:
    DrumRowLabels();
    ~DrumRowLabels() override;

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
    /** Fired when either button goes down on a row's name, before its click or its menu. */
    std::function<void(int pitch)> onRowPressed;
    /** Fired when a row's name is pressed (click, Space or an accessibility press). */
    std::function<void(int pitch)> onRowClicked;
    /** Fired for a right-click on a row's name, with the pointer's screen position. */
    std::function<void(int pitch, juce::Point<int> screenPoint)> onRowContextMenu;

    void setRows(std::vector<Row> rows);
    /** Which row control `component` is: the row's pitch and its column (0 name, 1 mute, 2 solo). */
    struct ControlRef {
        int pitch = 0;
        int column = 0;
    };
    std::optional<ControlRef> controlOf(const juce::Component* component) const;
    /** The row's control in `column`, or null when `pitch` has no row. */
    juce::Button* getControl(int pitch, int column) const;
    /** The kit whose hits light the rows: each shown pad lights the row on its note. No kit puts every light out. */
    void setKit(const KitRows* kit);
    /** How brightly the row on `pitch` is lit, 0 to 1. */
    float lightLevel(int pitch) const;
    /** Test seam: the watcher, to step without VBlank frames. */
    HitLights& lightsForTest() noexcept { return *lights_; }
    /** Test mode: the lit rows and each row's hit count. */
    void addTestModeState(juce::DynamicObject& into) const;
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
    std::vector<std::pair<int, int>> padNotes_; // shown pad index, its note
    std::function<std::uint32_t(int)> padHits_;
    const void* hitSource_ = nullptr;
    std::unique_ptr<HitLights> lights_;
    std::unique_ptr<juce::Component> testState_; // "drumRowLights": what test mode reads about the light

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumRowLabels)
};

} // namespace synth::ui
