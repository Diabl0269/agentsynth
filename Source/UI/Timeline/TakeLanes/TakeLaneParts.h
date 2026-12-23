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

// The two parts of a track's take lanes (docs/timeline/take-comping.md): a cell in the header column and a row in the
// lanes region. TimelineTakeLanes owns both and keeps them in step with the document.
namespace synth::ui {

class RestoredColourGlide;

/** A header-column cell: the "N takes" strip under a track (a chevron that folds its lanes out), or one take lane's
 *  name. Focusable for the keyboard; Enter and Space press it. */
class TakeHeader
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    enum class Kind { Summary, Lane };

    explicit TakeHeader(Kind kind);
    ~TakeHeader() override;

    /** `openness` is the fold's, 0 to 1 (the chevron turns with it). `playing` marks a lane that the comp plays
     *  somewhere. */
    void setContent(const juce::String& label, const juce::String& title, const juce::String& tooltip,
                    juce::Colour trackColour, float openness, bool playing);
    void setOpenness(float openness);
    /** The track colour as drawn now: it eases on a mute (DrawnMuted.h). */
    juce::Colour drawnColour() const;
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }
    std::function<void()> onPress;        // click, Enter or Space
    std::function<void(int)> onMoveFocus; // Up / Down: -1 or +1

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    Kind kind_;
    juce::String label_;
    juce::Colour colour_;
    std::unique_ptr<RestoredColourGlide> colourGlide_;
    float openness_ = 0.0f;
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

    std::function<void(double, double)> onSwipe; // [from, to) beats, on release or Enter
    std::function<void(int)> onMoveFocus;        // Up / Down
    std::function<void()> onFocused;             // this lane is the active one
    std::function<double()> playheadBeat;        // where the keyboard range starts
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
