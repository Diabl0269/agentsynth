#pragma once

// Decides which cable the live scope shows and when (docs/layout/cables.md#cable-scope): the one the port connections
// panel highlights, else the one under the pointer, after the pointer has rested on it for a moment. One per canvas,
// owned by graph_editor_paint::CanvasMemo and stepped by the editor's existing 30 Hz tick; it has no timer.

#include "UI/Graph/GraphEditor/GraphEditorTypes.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class AudioEngine;
class GraphEditor;
namespace synth {
struct CableTap;
}

namespace synth::ui {

class CableScopePopup;

class CableScopeController {
public:
    using CableId = graph_editor_types::CableId;
    using VisibleCable = graph_editor_types::VisibleCable;

    static constexpr double kShowDelayMs = 350.0;

    CableScopeController(GraphEditor& editor, juce::Component& content, AudioEngine& engine);
    ~CableScopeController();
    CableScopeController(const CableScopeController&) = delete;
    CableScopeController& operator=(const CableScopeController&) = delete;

    /** The canvas' mouseMove, after it set its tooltip: the pointer is at `pos` (the editor's space) over `cable`, or
     *  over none. Over a cable with a scope the canvas' general hint gives way; a poly badge or curve chip keeps its
     *  own tooltip and the scope stays away. */
    void pointerMoved(juce::Point<int> pos, const std::optional<VisibleCable>& cable);
    /** A press on the canvas (a pan, a cable or knob drag, a menu): hides the scope until the pointer moves again. */
    void pressed();
    /** The editor's tick; `hovered` is the cable under the pointer, or none while a drag is on. Costs a few comparisons
     *  while no cable is looked at. */
    void tick(const std::optional<CableId>& hovered);

    /** The cable being timed or shown. */
    const std::optional<CableId>& currentCable() const noexcept { return current_; }
    /** Null until a cable was first shown. */
    CableScopePopup* popup() const noexcept { return popup_.get(); }

    /** The raw channels `cable` leaves from; nothing for a cable with no signal to draw (MIDI) or a node that is gone.
     */
    static std::optional<synth::CableTap> tapFor(AudioEngine& engine, const VisibleCable& cable);

    /** Test seam: the clock the delay is measured on, in milliseconds. */
    std::function<double()> nowMs;

private:
    struct Target {
        VisibleCable cable;
        bool fromPanel = false;
    };
    std::optional<Target> findTarget(const std::optional<CableId>& hovered);
    bool viewMoved();
    void drop();
    void show(const Target& target);
    juce::Rectangle<int> placeOnWire(const VisibleCable& cable) const;

    GraphEditor& editor_;
    juce::Component& content_;
    AudioEngine& engine_;
    std::unique_ptr<CableScopePopup> popup_; // a child of the editor, not of the zoomed canvas
    std::optional<CableId> current_;
    double since_ = 0.0;
    juce::AffineTransform view_;
    juce::Point<int> pointer_;
    bool pointerLive_ = false; // the pointer moved over the canvas since the last press, pan or zoom
};

} // namespace synth::ui
