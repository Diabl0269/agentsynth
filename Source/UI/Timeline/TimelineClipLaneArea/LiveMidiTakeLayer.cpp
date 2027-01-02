// LiveMidiTakeLayer.cpp
//
// A MIDI take's notes while it records. The recorder's live clips (MidiRecorder::livePreview, paired exactly as the
// commit will pair them) are drawn over the lane in the live-recording strip's look: the take's clip body in the
// track's colour, translucent, with its notes as lines placed the way a committed MIDI clip places them, so at Stop
// nothing changes hue. A held note grows with the playhead on every display frame; each frame repaints only the slivers
// that changed. The same notes are drawn on the piano roll when the clip it has open is on a track the take records.

#include "LiveMidiTakeLayer.h"
#include "ClipColourGlide.h"
#include "LiveTakeColours.h"
#include "TestMode/TestModeStateSource.h"
#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {

// A note line is drawn 1.2 px thick; its repaint area covers the anti-aliased edge and the rounded end.
constexpr int kNoteMargin = 2;
// The box's rounded outline sits inside its right edge; a growing box repaints this much of the old edge too.
constexpr int kBodyMargin = 4;

// The row a take's track is drawn in, or -1 when it has none (deleted mid-take, folded away).
int rowOf(const synth::TimelineDoc& doc, const TimelineRowLayout& layout, synth::TrackId track) {
    const auto& tracks = doc.getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i)
        if (tracks[(size_t)i].id == track)
            return layout.trackRowHeight(i) > 0 ? i : -1;
    return -1;
}

// Where the take's box ends: the playhead, so it grows smoothly like the held note line (never short of a note's end,
// which is further on after a loop wrap). A clip with no playhead (liveEnd 0) ends at its own length.
double bodyEnd(const synth::TakeClip& take) {
    if (take.liveEnd <= 0.0)
        return take.start + take.length;
    double end = take.liveEnd;
    for (const auto& n : take.notes)
        end = std::max(end, n.startBeat + n.lengthBeats);
    return end;
}

synth::Clip asClip(const synth::TakeClip& take) {
    synth::Clip clip;
    clip.startBeat = take.start;
    clip.lengthBeats = take.length;
    for (const auto& n : take.notes) {
        synth::MidiNote note;
        note.startBeat = n.startBeat - take.start;
        note.lengthBeats = n.lengthBeats;
        note.pitch = n.pitch;
        clip.notes.push_back(note);
    }
    return clip;
}

// Answers test-mode getState for the take being drawn: `liveTakes` (clips), `liveNotes` ("60@4.000+0.500h;..."
// pitch, absolute start and length in beats, `h` for a held note), `liveNoteCount`, `liveLongestHeld` (beats),
// `liveRollNotes` (how many the piano roll draws) and `liveRepaints`.
class LiveMidiProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit LiveMidiProbe(std::function<void(juce::DynamicObject&)> fill)
        : fill_(std::move(fill)) {
        setComponentID("timelineLiveMidi");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override { fill_(into); }

private:
    std::function<void(juce::DynamicObject&)> fill_;
};

} // namespace

//==============================================================================
// The roll's copy: the take's notes as boxes on the roll's own grid, for the tracks the open clip is on.
class LiveMidiTakeLayer::RollLayer : public juce::Component {
public:
    explicit RollLayer(PianoRollComponent& roll)
        : roll_(&roll) {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setAlwaysOnTop(true); // above the roll's own children without a toFront (a whole-roll repaint) per frame
        roll.addAndMakeVisible(this);
    }

    void show(const synth::TimelineDoc* doc, const std::vector<synth::TakeClip>& takes) {
        if (roll_ == nullptr)
            return;
        if (getBounds() != roll_->getLocalBounds())
            setBounds(roll_->getLocalBounds());
        std::vector<juce::Rectangle<int>> next;
        std::vector<synth::MidiNote> notes; // what each box is coloured by
        if (doc != nullptr && roll_->isOpen()) {
            const auto track = trackOfOpenClip(*doc);
            for (const auto& take : takes)
                if (take.track == track)
                    for (const auto& n : take.notes) {
                        next.push_back(rectFor(n));
                        synth::MidiNote note;
                        note.pitch = n.pitch;
                        note.velocity = n.velocity;
                        notes.push_back(note);
                    }
        }
        // A note whose box did not move costs nothing; a held one repaints from its old end to its new one.
        for (size_t i = 0; i < std::max(next.size(), rects_.size()); ++i) {
            const auto before = i < rects_.size() ? rects_[i] : juce::Rectangle<int>();
            const auto after = i < next.size() ? next[i] : juce::Rectangle<int>();
            if (before != after)
                repaint((before.isEmpty() ? after : after.isEmpty() ? before : before.getUnion(after)).expanded(1));
        }
        rects_ = std::move(next);
        notes_ = std::move(notes);
    }

    int getNoteCount() const noexcept { return (int)rects_.size(); }

    void paint(juce::Graphics& g) override {
        if (roll_ == nullptr || rects_.empty())
            return;
        g.reduceClipRegion(roll_->getNoteGridBounds());
        // The committed note's own colour (NoteColour.h: velocity, scale, per-pitch override), see-through while it
        // records.
        for (size_t i = 0; i < rects_.size() && i < notes_.size(); ++i) {
            const auto paint = roll_->notePaintFor(notes_[i]);
            const auto box = rects_[i].toFloat().reduced(0.5f, 1.0f);
            g.setColour(paint.fill.withMultipliedAlpha(0.7f));
            g.fillRoundedRectangle(box, 2.0f);
            g.setColour(paint.fill);
            g.drawRoundedRectangle(box, 2.0f, 1.0f);
        }
    }

private:
    synth::TrackId trackOfOpenClip(const synth::TimelineDoc& doc) const {
        const auto clipId = roll_->getClipId();
        for (const auto& track : doc.getTracks())
            for (const auto& clip : track.clips)
                if (clip.id == clipId)
                    return track.id;
        return {};
    }

    juce::Rectangle<int> rectFor(const synth::RecordedNote& n) const {
        const int left = (int)std::llround(roll_->beatToX(n.startBeat));
        const int right = (int)std::llround(roll_->beatToX(n.startBeat + n.lengthBeats));
        return {left, roll_->yForPitch(n.pitch), std::max(right - left, 1), (int)roll_->getPixelsPerSemitone()};
    }

    juce::Component::SafePointer<PianoRollComponent> roll_;
    std::vector<juce::Rectangle<int>> rects_;
    std::vector<synth::MidiNote> notes_;
};

//==============================================================================
LiveMidiTakeLayer::LiveMidiTakeLayer(TimelineClipLaneArea& lane)
    : lane_(lane) {
    setInterceptsMouseClicks(false, false);
    setAccessible(false);
    setAlwaysOnTop(true); // above lane children added later without a toFront (a whole-lane repaint) per frame
    lane.addAndMakeVisible(this);
    stateProbe_ = std::make_unique<LiveMidiProbe>([this](juce::DynamicObject& into) {
        juce::StringArray notes;
        double longestHeld = 0.0;
        for (const auto& take : takes_)
            for (const auto& n : take.notes) {
                if (n.held)
                    longestHeld = std::max(longestHeld, n.lengthBeats);
                notes.add(juce::String(n.pitch) + "@" + juce::String(n.startBeat, 3) + "+" +
                          juce::String(n.lengthBeats, 3) + (n.held ? "h" : ""));
            }
        into.setProperty("liveTakes", (int)takes_.size());
        into.setProperty("liveNotes", notes.joinIntoString(";"));
        into.setProperty("liveNoteCount", notes.size());
        into.setProperty("liveLongestHeld", longestHeld);
        into.setProperty("liveRollNotes", roll_ != nullptr ? roll_->getNoteCount() : 0);
        into.setProperty("liveRepaints", repaints_);
    });
    addChildComponent(stateProbe_.get());
    addChildComponent(landing_);
}

LiveMidiTakeLayer::~LiveMidiTakeLayer() = default;

// Created at first use: the timeline panel asks for it when it wires the playhead frames.
LiveMidiTakeLayer& TimelineClipLaneArea::getLiveMidiTakes() {
    if (liveMidi_ == nullptr)
        liveMidi_ = std::make_unique<LiveMidiTakeLayer>(*this);
    return static_cast<LiveMidiTakeLayer&>(*liveMidi_); // held as a Component so the lane's header needs no include
}

void LiveMidiTakeLayer::attachPianoRoll(PianoRollComponent* roll) {
    roll_ = roll != nullptr ? std::make_unique<RollLayer>(*roll) : nullptr;
}

int LiveMidiTakeLayer::getRollNoteCountForTest() const noexcept { return roll_ != nullptr ? roll_->getNoteCount() : 0; }

// Called on every playhead display frame (TimelinePanelComponent's onDrawnBeat), recording or not: with nothing
// recording the feed answers an empty list, and an empty list over an empty one changes nothing.
void LiveMidiTakeLayer::refresh() {
    if (feed_)
        show(feed_());
}

// As big as the lane, which resizes without telling its children.
void LiveMidiTakeLayer::followLaneBounds() {
    if (getBounds() != lane_.getLocalBounds())
        setBounds(lane_.getLocalBounds());
}

std::vector<LiveMidiTakeLayer::Shape> LiveMidiTakeLayer::shapesFor(const std::vector<synth::TakeClip>& takes) const {
    std::vector<Shape> shapes;
    const auto* doc = lane_.getTimelineDoc();
    if (doc == nullptr)
        return shapes;
    const auto layout = lane_.getRowLayout();
    for (const auto& take : takes) {
        Shape shape;
        const int row = rowOf(*doc, layout, take.track);
        if (row >= 0) {
            shape.body = TimelineClipLaneArea::computeClipRect(lane_.viewState_, layout, row, take.start,
                                                               bodyEnd(take) - take.start);
            const auto& track = doc->getTracks()[(size_t)row];
            const auto kitRows = lane_.noteRowsFor(track, asClip(take));
            const int rowHeight = shape.body.getHeight();
            for (const auto& n : take.notes) {
                // The committed clip's own placement (TimelineClipLaneArea::paintClip): the pitch scale down the row,
                // or a Drum Kit's shown pads.
                float pitchFrac = 1.0f - (float)juce::jlimit(0, 127, n.pitch) / 127.0f;
                if (!kitRows.pitches.empty()) {
                    const int kitRow = kitRows.rowOf(n.pitch);
                    if (kitRow < 0) {
                        shape.notes.emplace_back();
                        shape.lineY.push_back(0.0f);
                        continue;
                    }
                    pitchFrac = ((float)kitRow + 0.5f) / (float)kitRows.pitches.size();
                }
                const float lineY = (float)shape.body.getY() + 2.0f + pitchFrac * (float)(rowHeight - 4);
                shape.lineY.push_back(lineY);
                const int y = (int)std::floor(lineY);
                const int x0 = (int)std::floor(lane_.viewState_.beatToX(n.startBeat));
                const int x1 = (int)std::ceil(lane_.viewState_.beatToX(n.startBeat + n.lengthBeats));
                shape.notes.push_back(juce::Rectangle<int>(x0, y, std::max(1, x1 - x0), 1)
                                          .expanded(kNoteMargin)
                                          .getIntersection(shape.body));
            }
        }
        shapes.push_back(std::move(shape));
    }
    return shapes;
}

// The dirty area is per shape: a body that moved otherwise (the first note of a take) repaints the old and new body;
// otherwise each note whose area changed repaints its old and new area, so a held note costs the sliver it grew by. A
// take that came or went repaints its whole body.
void LiveMidiTakeLayer::show(std::vector<synth::TakeClip> takes) {
    followLaneBounds();
    auto next = shapesFor(takes);
    juce::Rectangle<int> dirty;
    const auto add = [&dirty](juce::Rectangle<int> area) {
        if (!area.isEmpty())
            dirty = dirty.isEmpty() ? area : dirty.getUnion(area);
    };
    for (size_t i = 0; i < std::max(next.size(), shapes_.size()); ++i) {
        const Shape* before = i < shapes_.size() ? &shapes_[i] : nullptr;
        const Shape* after = i < next.size() ? &next[i] : nullptr;
        const bool sameTake = before != nullptr && after != nullptr && takes_[i].track == takes[i].track;
        // The box's right edge follows the playhead: only the strip it grew by repaints, not the whole body.
        const bool grewRight =
            sameTake && before->body.getX() == after->body.getX() && before->body.getY() == after->body.getY() &&
            before->body.getHeight() == after->body.getHeight() && after->body.getRight() >= before->body.getRight();
        if (grewRight && before->body != after->body)
            add(after->body.withLeft(before->body.getRight() - kBodyMargin).expanded(1, 0));
        else if (!sameTake || before->body != after->body) {
            add(before != nullptr ? before->body : juce::Rectangle<int>());
            add(after != nullptr ? after->body : juce::Rectangle<int>());
            continue;
        }
        for (size_t n = 0; n < std::max(before->notes.size(), after->notes.size()); ++n) {
            const auto was = n < before->notes.size() ? before->notes[n] : juce::Rectangle<int>();
            const auto now = n < after->notes.size() ? after->notes[n] : juce::Rectangle<int>();
            if (was == now)
                continue;
            // Same line, longer: only the part it grew into.
            if (!was.isEmpty() && !now.isEmpty() && was.getY() == now.getY() && was.getX() == now.getX() &&
                now.getRight() > was.getRight())
                add(now.withLeft(was.getRight() - kNoteMargin));
            else {
                add(was);
                add(now);
            }
        }
    }
    if (roll_ != nullptr)
        roll_->show(lane_.getTimelineDoc(), takes);
    takes_ = std::move(takes);
    shapes_ = std::move(next);
    if (!dirty.isEmpty()) {
        lastDirty_ = dirty;
        ++repaints_;
        requestRepaint(dirty);
    }
}

void LiveMidiTakeLayer::land(const std::function<void()>& commit) {
    const bool hasTake = !takes_.empty();
    if (hasTake) {
        // Through the parent, which paints the ground under the lane: a see-through picture would show the clip at
        // once.
        if (auto* ground = lane_.getParentComponent())
            landing_.capture(*ground, lane_.getBoundsInParent());
        else
            landing_.capture(lane_, lane_.getLocalBounds());
    }
    commit();
    clear();
    if (hasTake)
        landing_.playAt(getLocalBounds());
}

void LiveMidiTakeLayer::requestRepaint(juce::Rectangle<int> area) { repaint(area); }

void LiveMidiTakeLayer::paint(juce::Graphics& g) {
    for (size_t i = 0; i < takes_.size() && i < shapes_.size(); ++i)
        paintTake(g, takes_[i], shapes_[i]);
}

// The live audio strip's body (TimelineClipLanePainting.cpp, paintLiveRecordingStrip) and a committed MIDI clip's note
// lines, in the track's colour: translucent, so it reads as "being recorded" beside a committed clip.
void LiveMidiTakeLayer::paintTake(juce::Graphics& g, const synth::TakeClip& take, const Shape& shape) const {
    const auto* doc = lane_.getTimelineDoc();
    if (doc == nullptr || shape.body.isEmpty() || !shape.body.expanded(2).intersects(g.getClipBounds()))
        return;
    const auto colours =
        liveTakeColoursFor(lane_.clipColours_->trackColour(*doc, take.track), synth::theme::themeOf(*this).colors.bg1);
    const auto bodyBounds = paintableRect(shape.body, g.getClipBounds()).toFloat().reduced(1.0f);
    g.setColour(colours.fill);
    g.fillRoundedRectangle(bodyBounds, 3.0f);
    g.setColour(colours.edge);
    g.drawRoundedRectangle(bodyBounds, 3.0f, 1.0f);

    g.setColour(colours.ink);
    for (size_t n = 0; n < take.notes.size() && n < shape.notes.size(); ++n) {
        const auto& area = shape.notes[n];
        if (area.isEmpty() || !area.intersects(g.getClipBounds()))
            continue;
        const auto& note = take.notes[n];
        const float y = shape.lineY[n];
        const auto x0 = (float)juce::jlimit((double)bodyBounds.getX(), (double)bodyBounds.getRight(),
                                            lane_.viewState_.beatToX(note.startBeat));
        const auto x1 = (float)juce::jlimit((double)bodyBounds.getX(), (double)bodyBounds.getRight(),
                                            lane_.viewState_.beatToX(note.startBeat + note.lengthBeats));
        if (x1 > x0)
            g.drawLine(x0, y, x1, y, 1.2f);
    }
}

} // namespace synth::ui
