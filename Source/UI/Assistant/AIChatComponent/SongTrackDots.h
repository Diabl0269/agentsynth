#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {
class KeyboardTip;
}

namespace synth::songsteps {
struct SongPlan; // AI/SongSteps/SongSteps.h
}

namespace synth {

// One dot per track of a finished song, in the colour the timeline gives that track, each with the track's name on
// hover (docs/ai/chat-component.md#the-song-card). The row is one Tab stop: Left and Right move the ringed dot.
class SongTrackDots
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kDotSize = 9;
    /** A dot's own square, big enough to hover and to hold the focus ring; the squares tile. */
    static constexpr int kCell = 15;

    /** The timeline's colour of the track with this name, or nothing when the project has no such track. */
    using ColourLookup = std::function<std::optional<juce::Colour>(const juce::String& trackName)>;

    SongTrackDots();
    ~SongTrackDots() override;

    /** Without a lookup (a card with no project behind it) the dots follow the palette in plan order. */
    void setColourLookup(ColourLookup lookup) { lookup_ = std::move(lookup); }
    void setPlan(const songsteps::SongPlan& plan);

    int heightFor(int width) const;
    int dotCount() const { return (int)dots_.size(); }
    juce::Component* dot(int index) const;
    juce::Colour dotColour(int index) const;
    int currentIndex() const { return current_; }
    void setCurrent(int index);

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;

private:
    class Dot;
    void describe();
    void showTip();

    ColourLookup lookup_;
    std::vector<std::unique_ptr<Dot>> dots_;
    juce::StringArray names_;
    int current_ = 0;
    std::unique_ptr<synth::ui::KeyboardTip> tip_; // the ringed mark's tip, while the keyboard is on the row
};

} // namespace synth
