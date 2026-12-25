#pragma once

#include "Timeline/TakeComp.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// The two parts of a take lane (docs/timeline/take-comping.md): a cell in the header column and a row in the lanes
// region. TimelineTakeLanes owns both and keeps them in step with the document.
namespace synth::ui {

class RestoredColourGlide;

/** The S on a take lane: the track header's solo look (a TextButton in the theme's solo colour, eased by the shared
 *  button state), a Tab stop whose Return and Space press it at once, and that tells its lane when it takes focus. */
class TakeSoloButton : public juce::TextButton {
public:
    TakeSoloButton();
    std::function<void()> onFocused;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType type) override;
};

/** A header-column cell: one take lane's name, with a bar in the track's colour that is lit while the composite plays
 *  something from that take, and its S at the right (lit while this take plays alone). Pressing the cell hands the
 *  keyboard to the lane's row. */
class TakeHeader
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    TakeHeader();
    ~TakeHeader() override;

    /** `playing` marks a lane that the comp plays somewhere. */
    void setContent(const juce::String& label, const juce::String& title, const juce::String& tooltip,
                    juce::Colour trackColour, bool playing);
    /** The S: lit when `soloed`; `title` is its screen-reader name, `tooltip` its hover text. */
    void setSolo(bool soloed, const juce::String& title, const juce::String& tooltip);
    /** The track colour as drawn now: it eases on a mute (DrawnMuted.h). */
    juce::Colour drawnColour() const;
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }
    std::function<void()> onPress; // click
    std::function<void()> onSolo;  // the S was pressed (click, Space or Enter)
    TakeSoloButton& soloButton() noexcept { return solo_; }
    bool soloButtonHasFocus() const { return solo_.hasKeyboardFocus(false); }

    static constexpr int kSoloWidth = 22;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    TakeSoloButton solo_;
    juce::String label_;
    juce::Colour colour_;
    std::unique_ptr<RestoredColourGlide> colourGlide_;
    bool playing_ = false;
};

/** What a lane row draws: one take, and which stretches of it the comp plays. */
struct TakeLaneModel {
    Take take;
    std::vector<std::pair<double, double>> played; // beats the comp plays from this take
    juce::Colour colour;
};

/** One take lane's row in the lanes region. The pointer drags a range across it (a swipe: that stretch of the
 *  composite now plays this take); the keys move a bar range and Enter swipes it. */
class TakeBody
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    TakeBody(TimelineViewState& view, std::function<double()> beatsPerBar, std::function<double()> secondsPerBeat);
    ~TakeBody() override;

    void setModel(TakeLaneModel model, const juce::String& title);
    const TakeLaneModel& getModel() const noexcept { return model_; }
    /** The model's colour as drawn now: it eases on a mute (DrawnMuted.h). */
    juce::Colour drawnColour() const;
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }
    /** (beat range, then repaint) the swipe in progress, for tests and the keyboard preview. */
    std::optional<std::pair<double, double>> pendingRange() const noexcept { return pending_; }

    std::function<void(double, double)> onSwipe;   // [from, to) beats, on release or Enter
    std::function<void(int)> onMoveFocus;          // Up / Down
    std::function<void()> onFocused;               // this lane is the active one
    std::function<double()> playheadBeat;          // where the keyboard range starts
    std::function<const TempoMapData*()> tempoMap; // the song's, or null
    /** Paints the take's waveform into `rect` (the lane's own painter); null leaves the lane without one. */
    std::function<bool(juce::Graphics&, const Clip&, juce::Rectangle<int>, juce::Colour)> paintWaveform;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;

    /** The grid-snapped beat under local x, limited to the take's span. */
    double beatAt(int x) const;

private:
    double unit() const;
    void startKeyboardRange();

    TimelineViewState& view_;
    std::function<double()> beatsPerBar_;
    std::function<double()> secondsPerBeat_;
    TakeLaneModel model_;
    std::unique_ptr<RestoredColourGlide> colourGlide_;
    std::optional<std::pair<double, double>> pending_;
    double anchor_ = 0.0;
    bool dragging_ = false;
    bool keyboardRange_ = false;
};

} // namespace synth::ui
