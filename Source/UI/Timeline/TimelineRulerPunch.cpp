// TimelineRulerComponent's punch range: the two flags in the marker band, the wash between them, their drag and click,
// and the glide when the range changes from anywhere but their own drag. The class is declared in
// TimelineRulerComponent.h; the range itself is the transport document's (docs/timeline/punch.md).

#include "Transport/TransportService.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// A flag's level: 0 gone (no range), 1 greyed (punch off), 2 lit. The glide eases between them, so a range appearing
// fades in greyed-then-lit, and switching punch on or off fades the colour.
constexpr float kPunchGone = 0.0f;
constexpr float kPunchGreyed = 1.0f;
constexpr float kPunchLit = 2.0f;
constexpr float kPunchWashAlpha = 0.10f;
constexpr float kPunchStemAlpha = 0.75f;
constexpr float kPunchGreyedAlpha = 0.7f;
constexpr float kPunchHoverBrighten = 0.25f;

juce::String punchEdgeText(TimelineRulerComponent::PunchEdge edge) {
    return edge == TimelineRulerComponent::PunchEdge::In ? "In" : "Out";
}

int punchKeyOf(TimelineRulerComponent::PunchEdge edge) { return edge == TimelineRulerComponent::PunchEdge::In ? 0 : 1; }
} // namespace

juce::Rectangle<float> TimelineRulerComponent::punchTabBounds(PunchEdge edge, double beat) const {
    const float top = std::max(0.0f, rulerLabelRowHeight(getHeight()));
    const float width = markerFlagWidthFor(punchEdgeText(edge).length());
    const float x = (float)mapBeatToX(beat);
    // In runs right of its line and Out left of its, so the pair brackets the range from inside.
    return {edge == PunchEdge::In ? x : x - width, top, width, std::min(kMarkerFlagHeight, (float)getHeight() - top)};
}

std::vector<TimelineRulerComponent::PunchFlag> TimelineRulerComponent::buildPunchFlags() const {
    std::vector<PunchFlag> flags;
    if (transport_ == nullptr || getWidth() <= 0 || getHeight() <= 0)
        return flags;
    const auto& doc = transport_->getDocumentState();
    if (!doc.hasPunchRange())
        return flags;
    const float level = doc.punchEnabled ? kPunchLit : kPunchGreyed;
    for (const auto edge : {PunchEdge::In, PunchEdge::Out}) {
        const double beat = edge == PunchEdge::In ? doc.punchStartBeat : doc.punchEndBeat;
        const auto bounds = punchTabBounds(edge, beat);
        if (bounds.getRight() < 0.0f || bounds.getX() > (float)getWidth())
            continue;
        flags.push_back({edge, beat, bounds, punchEdgeText(edge), level});
    }
    return flags;
}

std::optional<TimelineRulerComponent::PunchEdge> TimelineRulerComponent::punchFlagAt(juce::Point<float> pos) const {
    const auto flags = buildPunchFlags();
    for (auto it = flags.rbegin(); it != flags.rend(); ++it)
        if (it->bounds.contains(pos))
            return it->edge;
    return std::nullopt;
}

void TimelineRulerComponent::setPunchShortcut(const juce::String& toggleKey) {
    punchShortcut_ = toggleKey;
    setHoveredPunch(hoveredPunch_); // the open tooltip words follow
}

void TimelineRulerComponent::setHoveredPunch(std::optional<PunchEdge> edge) {
    const bool changed = edge != hoveredPunch_;
    hoveredPunch_ = edge;
    if (!edge) {
        setTooltip({});
    } else {
        const auto what =
            *edge == PunchEdge::In ? "Punch in: recording starts here. " : "Punch out: recording stops here. ";
        const auto key = punchShortcut_.isEmpty() ? juce::String() : " (" + punchShortcut_ + ")";
        setTooltip(juce::String(what) +
                   "Drag to move it; Cmd+click switches punch off, a click on a grey flag switches it on" + key);
    }
    if (changed) {
        applyHoverCursor();
        repaint();
    }
}

// What the flags rest at now, read from the transport and adopted without a glide: the drag's own frames, and the
// baseline a glide starts from.
void TimelineRulerComponent::adoptPunchState() {
    if (transport_ == nullptr)
        return;
    const auto& doc = transport_->getDocumentState();
    punchKnown_ = {doc.punchStartBeat, doc.punchEndBeat, doc.punching()};
    if (doc.hasPunchRange()) {
        const float level = doc.punchEnabled ? kPunchLit : kPunchGreyed;
        punchResting_[0] = {(float)doc.punchStartBeat, level};
        punchResting_[1] = {(float)doc.punchEndBeat, level};
    } else {
        punchResting_[0].y = punchResting_[1].y = kPunchGone;
    }
    punchTween_->clear();
    repaint();
}

void TimelineRulerComponent::syncPunchFlags() {
    if (transport_ == nullptr || draggingPunch_)
        return;
    const auto& doc = transport_->getDocumentState();
    const PunchState now{doc.hasPunchRange() ? doc.punchStartBeat : 0.0, doc.hasPunchRange() ? doc.punchEndBeat : 0.0,
                         doc.punching()};
    const bool ranged = doc.hasPunchRange();
    if (now == punchKnown_ && (ranged || punchResting_[0].y == kPunchGone))
        return;
    punchKnown_ = now;
    for (const auto edge : {PunchEdge::In, PunchEdge::Out}) {
        const int key = punchKeyOf(edge);
        const float beat = (float)(edge == PunchEdge::In ? doc.punchStartBeat : doc.punchEndBeat);
        const juce::Point<float> from = punchTween_->drawnAt(key, punchResting_[key]);
        // A range that goes keeps its last place while it fades out; one that comes fades in where it lands.
        const juce::Point<float> to{ranged ? beat : punchResting_[key].x,
                                    ranged ? (doc.punchEnabled ? kPunchLit : kPunchGreyed) : kPunchGone};
        const juce::Point<float> start =
            punchResting_[key].y == kPunchGone ? juce::Point<float>{to.x, kPunchGone} : from;
        punchResting_[key] = to;
        punchTween_->retarget(key, start, to, true);
    }
    repaint();
    viewChanged(); // the flags beside the punch tabs ease to the room they leave
}

//==============================================================================
void TimelineRulerComponent::paintPunchWash(juce::Graphics& g) const {
    const auto drawn0 = punchTween_->drawnAt(0, punchResting_[0]);
    const auto drawn1 = punchTween_->drawnAt(1, punchResting_[1]);
    const float lit = juce::jlimit(0.0f, 1.0f, std::min(drawn0.y, drawn1.y) - kPunchGreyed);
    if (lit <= 0.0f)
        return;
    const float x0 = (float)mapBeatToX(drawn0.x);
    const float x1 = (float)mapBeatToX(drawn1.x);
    g.setColour(juce::Colour(TimelineTransportBar::kRecordRedArgb).withAlpha(kPunchWashAlpha * lit));
    g.fillRect(std::max(0.0f, x0), 0.0f, std::max(0.0f, std::min((float)getWidth(), x1) - std::max(0.0f, x0)),
               (float)getHeight());
}

void TimelineRulerComponent::paintPunch(juce::Graphics& g) const {
    if (transport_ == nullptr)
        return;
    using namespace synth::theme;
    const auto& colors = themeOf(*this).colors;
    const juce::Colour red(TimelineTransportBar::kRecordRedArgb);
    const juce::Font font{juce::FontOptions(kMarkerFlagFontHeight)};
    g.setFont(font);
    for (const auto edge : {PunchEdge::In, PunchEdge::Out}) {
        const int key = punchKeyOf(edge);
        const auto drawn = punchTween_->drawnAt(key, punchResting_[key]);
        const float opacity = juce::jlimit(0.0f, 1.0f, drawn.y);
        if (opacity <= 0.0f)
            continue;
        const float lit = juce::jlimit(0.0f, 1.0f, drawn.y - kPunchGreyed);
        const bool hot = hoveredPunch_ == edge || draggingPunch_ == edge;
        auto fill = colors.textMuted.withAlpha(kPunchGreyedAlpha).interpolatedWith(red, lit);
        if (hot)
            fill = fill.brighter(kPunchHoverBrighten);
        const auto bounds = punchTabBounds(edge, drawn.x);
        if (bounds.getRight() < 0.0f || bounds.getX() > (float)getWidth())
            continue;
        const float stemX = edge == PunchEdge::In ? bounds.getX() : bounds.getRight() - kMarkerStemWidth;

        // The stem names the exact beat, as a marker's does: faded across the numbers, solid across the tab.
        g.setColour(fill.withAlpha(kPunchStemAlpha * opacity));
        g.fillRect(stemX, 0.0f, kMarkerStemWidth, bounds.getY());
        g.setColour(fill.withAlpha(opacity));
        g.fillRect(stemX, bounds.getY(), kMarkerStemWidth, bounds.getHeight());
        g.fillRect(bounds);
        g.setColour(fill.darker(0.5f).withAlpha(opacity));
        g.drawRect(bounds, 1.0f);
        g.setColour(markerLabelColourFor(fill).withAlpha(opacity));
        g.drawText(punchEdgeText(edge), bounds.reduced(kMarkerFlagPadX, 0.0f).toNearestInt(),
                   juce::Justification::centred, false);
    }
}

//==============================================================================
// A press on a flag: Cmd+click switches punch off, anything else starts the drag. True when the flag took the press
// (right button included: a menu has nothing to offer a flag, and the zone gesture below must not seek under it).
bool TimelineRulerComponent::handlePunchMouseDown(const juce::MouseEvent& e) {
    if (transport_ == nullptr)
        return false;
    const auto edge = punchFlagAt(e.position);
    if (!edge)
        return false;
    if (e.mods.isPopupMenu())
        return true;
    const auto& doc = transport_->getDocumentState();
    if (e.mods.isCommandDown()) {
        transport_->setPunch(doc.punchStartBeat, doc.punchEndBeat, false);
        adoptPunchState();
        return true;
    }
    draggingPunch_ = edge;
    punchBefore_ = {doc.punchStartBeat, doc.punchEndBeat, doc.punchEnabled};
    const double beat = *edge == PunchEdge::In ? doc.punchStartBeat : doc.punchEndBeat;
    punchGrabOffsetBeats_ = mapXToBeat((double)e.position.x) - beat;
    punchDragMoved_ = false;
    return true;
}

// The flag under the pointer at `x`, snapped and kept clear of the other flag by the shortest range; a mouse move and
// an edge-scroll tick both land here. The transport takes every step, so the flags, the wash and the lanes follow
// live; the undo step is recorded by the transport poll once the value has settled.
void TimelineRulerComponent::previewPunchAt(double x) {
    if (!draggingPunch_ || transport_ == nullptr)
        return;
    const auto& doc = transport_->getDocumentState();
    const bool isIn = *draggingPunch_ == PunchEdge::In;
    const double reserve = isIn ? (double)markerFlagWidthFor(2) : 0.0;
    double beat = std::max(0.0, snappedBeatInView(x, punchGrabOffsetBeats_, reserve));
    if (isIn)
        beat = std::min(beat, doc.punchEndBeat - synth::kMinPunchLengthBeats);
    else
        beat = std::max(beat, doc.punchStartBeat + synth::kMinPunchLengthBeats);
    beat = std::max(0.0, beat);
    const double start = isIn ? beat : doc.punchStartBeat;
    const double end = isIn ? doc.punchEndBeat : beat;
    if (start == doc.punchStartBeat && end == doc.punchEndBeat)
        return; // no new information: nothing to post, nothing to repaint
    transport_->setPunch(start, end, doc.punchEnabled);
    adoptPunchState();
}

// Release. A drag has already moved the range; a press that never moved switches a greyed range on (as a click on a
// greyed brace re-arms the loop) and otherwise does nothing, so a stray click cannot disturb a lit one.
void TimelineRulerComponent::finishPunchDrag(bool moved) {
    draggingPunch_.reset();
    punchDragMoved_ = false;
    if (!moved && transport_ != nullptr) {
        const auto& doc = transport_->getDocumentState();
        if (doc.hasPunchRange() && !doc.punchEnabled)
            transport_->setPunch(doc.punchStartBeat, doc.punchEndBeat, true);
    }
    syncPunchFlags(); // a click that switched it on fades the colour; a drag has already adopted every step
}

// Esc: the flag goes back to where the drag began and nothing is left to record.
void TimelineRulerComponent::cancelPunchDrag() {
    if (transport_ != nullptr)
        transport_->setPunch(punchBefore_.start, punchBefore_.end, punchBefore_.on);
    draggingPunch_.reset();
    punchDragMoved_ = false;
    adoptPunchState();
}

} // namespace synth::ui
