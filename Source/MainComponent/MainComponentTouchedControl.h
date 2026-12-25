#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "UI/Assistant/AIChatComponent/SelectionContext.h"
#include "UI/Assistant/AskSynthyControl.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth {
class TimelineDoc;
namespace ui {
class TimelineRulerComponent;
}
} // namespace synth

/** The control the user touched last (a press on it, or the keys reaching it) on a card, in a popover or window a card
 *  opened, on a macro's face or a mixer strip, or the timeline marker pressed last: the AI panel shows it as a chip
 *  that follows (docs/ai/chat-component.md#selection-as-context). Pressing anything else leaves it; a click on the
 *  empty canvas, its owner's deletion and a project load clear it. Holds an identity, not the component: an applied
 *  edit or an undo rebuilds cards and strips. One per app window. Message thread only. */
class MainComponentTouchedControl
    : private juce::MouseListener
    , private juce::FocusChangeListener {
public:
    struct Sources {
        GraphEditor& canvas;
        synth::ui::TimelineRulerComponent& ruler;
        const synth::TimelineDoc& doc;
        std::function<juce::Component*()> mixer; ///< the panel that holds the strips
        std::function<const synth::TempoMapData*()> meter;
    };
    explicit MainComponentTouchedControl(Sources sources);
    ~MainComponentTouchedControl() override;

    /** What was touched last, by the names it and its owner have now; none when nothing was or its owner is gone. */
    std::optional<synth::selectionctx::Part> part();
    /** Another project is open: node ids start over, so what was touched names nothing in it. */
    void forget();

private:
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void globalFocusChanged(juce::Component* focused) override;
    void touch(const juce::Component* component);
    juce::String stripNameNow();

    Sources from_;
    std::optional<synth::ui::asksynthy::ControlRef> control_;
    synth::MarkerId marker_;
    juce::Component::SafePointer<juce::Component> strip_; // where the touched strip's name was read last
};
