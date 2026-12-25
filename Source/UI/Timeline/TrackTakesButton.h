#pragma once

#include "UI/Timeline/TrackShowModuleButton.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

// The track header's Takes button (docs/timeline/take-comping.md#the-lanes): stacked lines and, when the header is tall
// enough to read it, the take count, beside the binding chip. It shows and hides the take lanes under the track and is
// lit (accent) while they are open. It only reports a press (onClick); what the press does is the take lanes'. It is a
// TrackShowModuleButton in behaviour (a Tab stop, Return and Space press it, a click never pulls focus off the row).
class TrackTakesButton : public TrackShowModuleButton {
public:
    /** Where the icon and the count sit. Both are centred on the same horizontal line; the count is empty when the
     *  header is too short to read it (the tooltip then says the number). Local coordinates. */
    struct Layout {
        juce::Rectangle<float> icon;
        juce::Rectangle<float> count; // the digits' own box (cap height), empty when not shown
        bool showsCount = false;
    };

    static constexpr int kMinHeightForCount = 14; // below this the number is dropped and the icon stands alone

    TrackTakesButton();

    /** `takes` takes on `trackName`; `open` when the lanes are showing. `shortcut` is the action's current binding. */
    void setTakes(int takes, bool open, const juce::String& trackName, const juce::String& shortcut);
    /** Shows or hides the button (a track with takes shows it); the header lays its row out again around the change. */
    void setShown(bool shown);
    /** How lit the button is, 0 (lanes closed) to 1 (open): the fold's openness moves it, so the button and the lanes
     *  ease together. */
    void setLit(float amount);
    float getLit() const noexcept { return lit_; }
    int getTakeCount() const noexcept { return takes_; }

    /** The width the button needs at height `height` to hold the icon and (when it fits) the count of `takes`. */
    static int preferredWidth(int takes, int height);
    /** The icon and the count for a button of `width` by `height`. The one place the geometry is decided: paint and the
     *  tests both read it. */
    static Layout layoutFor(int width, int height, int takes);
    Layout currentLayout() const { return layoutFor(getWidth(), getHeight(), takes_); }
    /** The count's text ("3", or "99+"). */
    static juce::String countText(int takes);

    juce::String getTooltip() override;
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    int takes_ = 0;
    float lit_ = 0.0f;
    bool open_ = false;
    juce::String baseTooltip_;
};

} // namespace synth::ui
