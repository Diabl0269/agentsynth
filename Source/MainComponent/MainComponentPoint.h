#pragma once

// The app's half of Point (UI/Assistant/PointOverlay.h): what a box or a click over the project means, the outlines it
// leaves, and what lighting or selecting a point does. Owned by MainComponentNameLinks, which holds the wash and the
// parts. Message thread only. docs/ai/chat-component.md#point

#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"
#include "UI/Assistant/PointOverlay.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

struct MainComponentNameLinks;
namespace synth {
class AIChatComponent;
}

class MainComponentPoint {
public:
    MainComponentPoint(MainComponentNameLinks& links, std::function<juce::Rectangle<int>()> workArea);
    ~MainComponentPoint();

    /** Wires the chat's point chips both ways (a chip's x, its hover, a send) and keeps the overlay off the panel. */
    void connect(synth::AIChatComponent& chat);
    synth::ui::PointOverlay& overlay() { return *overlay_; }

    /** The numbers of the points whose outlines are up, field and sent. */
    std::vector<int> liveNumbers() const;
    /** Lights the outline of point `number` with the wash, or lets it go. */
    void light(int number, bool on);
    /** Selects what point `number` covers (the first part plain, the rest added; all added with `additive`). */
    void select(int number, bool additive);
    /** Where point `number` is now in the host: its parts' areas together, or the box a control was pointed at. */
    juce::Rectangle<int> areaOf(int number);
    /** Adds what Point reports to the test-mode probe. */
    void addProbe(juce::DynamicObject& into) const;

private:
    struct Point {
        int number = 0;
        std::vector<synth::namelinks::PartRef> parts;
        juce::Rectangle<int> fallback; // the box of a control, which no part covers
        bool sent = false;
    };
    struct Resolved {
        juce::String text;
        std::vector<synth::namelinks::PartRef> parts;
        juce::Rectangle<int> fallback;
    };

    std::optional<Resolved> resolveBox(juce::Rectangle<int> box);
    std::optional<Resolved> resolveClick(juce::Point<int> at);
    juce::String textOf(const std::vector<synth::namelinks::PartRef>& parts, int cables) const;
    synth::ui::PointOverlay::PickResult add(const std::optional<Resolved>& resolved);
    std::vector<synth::ui::PointOverlay::Candidate> candidates(juce::Component* before);
    void drop(int number);
    void clearSentPoints();
    void clearAll();
    void lightFromChip(int number, bool on);
    void hoverOutline(int number);
    Point* find(int number);

    MainComponentNameLinks& links_;
    std::unique_ptr<synth::ui::PointOverlay> overlay_;
    std::unique_ptr<juce::Component> probe_;
    juce::Component::SafePointer<synth::AIChatComponent> chat_;
    std::vector<Point> points_;
    std::vector<std::optional<synth::namelinks::PartRef>> candidateParts_;
    juce::String litCandidate_;
    int litNumber_ = 0;
    int lastAdded_ = 0;
};
