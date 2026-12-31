// EqClashPlacesPopover.h -- where in the song one track clashes with the edited EQ's, opened from its count in the EQ
// list (docs/layout/visualizers.md#scanning-the-whole-song).
#pragma once

#include "AudioEngine/Listening/ClashPlace.h"
#include "Transport/TempoMap.h"
#include "UI/Layout/ArrowKeyNavigation.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

/** Message thread only. Up, Down, Home and End walk the places, Return goes to one, Left and Right step from one to the
 *  next and go. Every other key goes to onKey, except Escape, which closes this alone. */
class EqClashPlacesPopover
    : public juce::Component
    , public PopoverContent
    , private juce::KeyListener
    , private juce::Timer {
public:
    struct SectionSpan {
        juce::String name;
        double startBeat = 0.0, endBeat = 0.0;
        bool operator==(const SectionSpan&) const = default;
    };
    struct View {
        juce::String track, edited;
        std::vector<synth::ClashPlace> places; // in song order, at least one
        std::optional<int> current;            // the one the playhead was last sent to, while its loop is set
        bool stale = false;
        double endBeat = 0.0;
        synth::TempoMapData map; // what the bars were counted in
        std::vector<SectionSpan> sections;
    };
    class Lane;
    class Row;

    EqClashPlacesPopover(View view, std::function<void(const synth::ClashPlace&)> goTo,
                         std::function<double()> playheadBeat);
    ~EqClashPlacesPopover() override;

    /** The places stay for as long as this is open; what is current, stale or renamed follows. */
    void update(const juce::String& track, const juce::String& edited, std::optional<int> current, bool stale);
    const View& getView() const noexcept { return view_; }

    std::function<bool(const juce::KeyPress&)> onKey;
    /** It starts to close, whichever way; may come more than once. */
    std::function<void()> onLeaving;

    void focusFirstRow();
    std::vector<juce::Button*> getRows() const;
    juce::Viewport& getViewport() noexcept { return viewport_; }
    juce::String getFootNote() const { return footNote(view_.stale); }

    bool growsFromOpener() const override { return true; }
    void onPopoverLeaving() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyForTest(const juce::KeyPress& key) { return keyPressed(key, this); }

    static constexpr int kWidth = 362;
    static constexpr int kRowHeight = 26;
    static constexpr int kMostRowsShown = 8;

private:
    bool keyPressed(const juce::KeyPress& key, juce::Component* originating) override; // the viewport's
    void timerCallback() override;
    static juce::String footNote(bool stale);
    void step(int direction);
    void go(int index);
    int focusedRow() const;

    View view_;
    const std::function<void(const synth::ClashPlace&)> goTo_;
    const std::function<double()> playheadBeat_;
    std::unique_ptr<Lane> lane_;
    juce::Component list_;
    std::vector<std::unique_ptr<Row>> rows_;
    juce::Viewport viewport_;
    ScrollIntoViewOnFocus reveal_{viewport_};
    ArrowKeyNavigation arrows_{*this};
    FadeAmount stale_{*this};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqClashPlacesPopover)
};

} // namespace synth::ui
