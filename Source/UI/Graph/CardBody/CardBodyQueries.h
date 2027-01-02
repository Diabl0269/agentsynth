#pragma once

// Questions other parts of the app ask a card body, answered without the whole CardBody.h: that header reaches over a
// hundred .cpp files, and a caller that only asks one question should not be rebuilt by every card body change.
// Defined in CardBody.cpp.

#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

namespace synth {

class CardBody;
enum class CardView;

/** Where a card body's last layout put a keyboard stop in its lane grid (lane, column, place in the column) and the
 *  grid's top-left in card pixels. docs/layout/module-card-layout.md#lane-presentation. */
struct CardLaneStop {
    int lane = -1;
    int column = 0;
    int row = 0;
    int gridX = 0;
    int gridY = 0;
    bool sync = false;     // the lane's Sync button: it sorts after the control it syncs and that control's mod dot
    bool feelCell = false; // except over a length knob, where it sorts before the knob
};

/** `component` (a body widget, or a child of one) in `body`'s lane grid; nothing outside the grid. */
std::optional<CardLaneStop> cardBodyLaneStopOf(const CardBody& body, const juce::Component* component);

/** The y range (card pixels) of `body`'s mode row after its last layout, or nothing without one. The keyboard order
 *  reads every stop inside it as one line, so a pill and a choice of the row follow their left to right order. */
std::optional<juce::Range<int>> cardBodyModeRowBand(const CardBody& body);

/** True when the layout `body` was built from has changed since (CardBody::isStaleFor). */
bool cardBodyIsStaleFor(const CardBody& body, const juce::AudioProcessorGraph::Node& node);

/** The view `body` shows for `view`, or null (CardBody::findView). */
juce::Component* cardBodyViewOf(const CardBody& body, CardView view);

} // namespace synth
