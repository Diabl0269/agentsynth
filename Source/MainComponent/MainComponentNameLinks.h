#pragma once

// The app's half of the links in Synthy's replies (UI/Assistant/AIChatComponent/ChatNameLinks.h): which parts of the
// open project a name may mean, and what hover, click and double click do to them. Message thread only.
// docs/ai/chat-component.md#names-in-replies

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

class GraphEditor;
class MainComponentPoint;
namespace synth {
class TimelineDoc;
namespace ui {
class TimelinePanelComponent;
class PartLitWash;
} // namespace ui
} // namespace synth

struct MainComponentNameLinks {
    /** What showing a part may need first: the canvas or the timeline is raised (the dock opened) when it is away. */
    struct Views {
        std::function<void()> showCanvas;
        std::function<void()> showTimeline;
        std::function<juce::Rectangle<int>()> workArea; ///< What Point covers (the window without the AI panel).
    };

    ~MainComponentNameLinks();

    /** Every card (numbered as the selection chips number them), track and clip of the open project. */
    std::vector<synth::namelinks::PartRef> parts();
    /** Lights the part (fading in over `host`'s other children) or lets it go; nothing when it is off screen. */
    void light(const synth::namelinks::PartRef& part, bool on);
    /** Selects the part (Cmd adds it); the view moves only when the part is off screen. */
    void select(const synth::namelinks::PartRef& part, bool additive);
    /** Selects the part alone, then centres the view on it and zooms in. */
    void reveal(const synth::namelinks::PartRef& part);

    /** Point: what a box over the project means and the outlines it leaves (MainComponentPoint.h). */
    MainComponentPoint& point() { return *point_; }

    /** The wash on top of the window, and the area it would cover for `part` now (empty off screen). */
    synth::ui::PartLitWash& wash();
    juce::Rectangle<int> areaOf(const synth::namelinks::PartRef& part);

    GraphEditor& graph;
    synth::ui::TimelinePanelComponent& timeline;
    const synth::TimelineDoc& doc;
    juce::Component& host;
    Views views;

    friend std::unique_ptr<MainComponentNameLinks> wireNameLinks(GraphEditor&, synth::ui::TimelinePanelComponent&,
                                                                 const synth::TimelineDoc&, juce::Component&, Views);
    MainComponentNameLinks(GraphEditor& graph, synth::ui::TimelinePanelComponent& timeline,
                           const synth::TimelineDoc& doc, juce::Component& host, Views views);

private:
    void revealClipView(synth::ClipId id);
    std::unique_ptr<synth::ui::PartLitWash> wash_;
    std::unique_ptr<MainComponentPoint> point_;
    std::unique_ptr<juce::Component> probe_;
};

/** Installs the hooks for `graph`, `timeline` and `doc` and adds the light layer and the test probe to `host` (the main
 *  window). The result removes both and the hooks when it goes. */
std::unique_ptr<MainComponentNameLinks> wireNameLinks(GraphEditor& graph, synth::ui::TimelinePanelComponent& timeline,
                                                      const synth::TimelineDoc& doc, juce::Component& host,
                                                      MainComponentNameLinks::Views views);
