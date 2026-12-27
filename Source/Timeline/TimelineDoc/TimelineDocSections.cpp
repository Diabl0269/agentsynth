// Concern: sections - the editing operations (make, place, move, remove, rename, time edits).
//
// Compound ops hold a SectionEditScope so an intermediate state never stamps one placement onto another; the scope
// runs one sync when the op ends, and only if that sync would change something.
#include "Timeline/ClipSourceTime.h"
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace synth {

using namespace detail;

namespace {

bool isValidSectionName(const juce::String& name) noexcept {
    return name.trim().isNotEmpty() && name.trim().length() <= TimelineDoc::kMaxMarkerTextLength;
}

bool isValidSpan(double startBeat, double endBeat) noexcept {
    return isFiniteAtOrAfterZero(startBeat) && std::isfinite(endBeat) && endBeat > startBeat;
}

} // namespace

void TimelineDoc::insertPlacementSorted(const SectionPlacement& placement) {
    const auto pos = std::lower_bound(placements.begin(), placements.end(), placement,
                                      [](const SectionPlacement& a, const SectionPlacement& b) {
                                          if (a.startBeat != b.startBeat)
                                              return a.startBeat < b.startBeat;
                                          return a.id.value < b.id.value;
                                      });
    placements.insert(pos, placement);
}

void TimelineDoc::removePlacementsOverlapping(double startBeat, double endBeat, PlacementId except) {
    placements.erase(std::remove_if(placements.begin(), placements.end(),
                                    [&](const SectionPlacement& p) {
                                        return p.id != except && p.startBeat < endBeat &&
                                               startBeat < p.startBeat + sectionLength(p.section);
                                    }),
                     placements.end());
}

// ---------------------------------------------------------------- time edits --

namespace {

void collectCrossing(const std::vector<Clip>& clips, double beat, std::vector<ClipId>& out) {
    for (const auto& clip : clips)
        if (clip.startBeat < beat && clip.startBeat + clip.lengthBeats > beat)
            out.push_back(clip.id);
}

// Making a section cuts the clips that play at its edges but leaves the takes whole, so a take can run past the bars a
// move is about to lift: its part inside them has to be a clip of its own to go along.
void cutTakesAtEdges(TimelineDoc& doc, double startBeat, double endBeat, const SongTempo& song) {
    for (const double beat : {startBeat, endBeat}) {
        std::vector<ClipId> crossing;
        for (const auto& track : doc.getTracks())
            for (const auto& lane : track.takeLanes)
                collectCrossing(lane.clips, beat, crossing);
        for (const auto id : crossing)
            splitClipAtSongBeat(doc, id, beat, song);
    }
}

// Under a changing tempo, a move that takes bars out before it opens room would measure the second cut where the clip
// has already landed, so that cut is made first, at the beat it sits on now.
void splitBeforeMoving(TimelineDoc& doc, double beat, const SongTempo& song) {
    if (!song.varies())
        return;
    std::vector<ClipId> crossing;
    for (const auto& track : doc.getTracks()) {
        collectCrossing(track.clips, beat, crossing);
        for (const auto& lane : track.takeLanes)
            collectCrossing(lane.clips, beat, crossing);
    }
    for (const auto id : crossing)
        splitClipAtSongBeat(doc, id, beat, song);
}

} // namespace

bool TimelineDoc::insertTime(double atBeat, double lengthBeats, const SongTempo& song) {
    return insertTimeSteps(atBeat, lengthBeats, song, false);
}

// `finishesSectionEdit`: the insert is the last step of a section edit begun by the caller, finished by its last
// mutation here.
bool TimelineDoc::insertTimeSteps(double atBeat, double lengthBeats, const SongTempo& song, bool finishesSectionEdit) {
    if (!isFiniteAtOrAfterZero(atBeat) || !isFinitePositive(lengthBeats) || !isFinitePositive(song.secondsPerBeat))
        return false;
    if (refuseTimeEdit())
        return false;

    SectionEditScope scope(*this);
    // A placement the new time lands inside would be cut in two; its music stays, it stops being a placement.
    const auto* inside = placementAt(atBeat);
    if (inside != nullptr && inside->startBeat < atBeat) {
        const auto id = inside->id;
        applyMutation([&] {
            placements.erase(std::remove_if(placements.begin(), placements.end(),
                                            [&](const SectionPlacement& p) { return p.id == id; }),
                             placements.end());
        });
    }

    for (const auto& row : allRows()) {
        std::vector<ClipId> crossing;
        if (const auto* clips = getRowClips(row))
            for (const auto& clip : *clips)
                if (clip.startBeat < atBeat && clip.startBeat + clip.lengthBeats > atBeat)
                    crossing.push_back(clip.id);
        for (const auto id : crossing)
            if (const auto* clip = getClip(id))
                splitClipAtTempo(id, atBeat - clip->startBeat, song);

        std::vector<std::pair<ClipId, double>> later;
        if (const auto* clips = getRowClips(row))
            for (const auto& clip : *clips)
                if (clip.startBeat >= atBeat)
                    later.emplace_back(clip.id, clip.startBeat);
        for (auto it = later.rbegin(); it != later.rend(); ++it)
            moveClip(it->first, it->second + lengthBeats);
    }

    applyMutation([&] {
        for (auto& track : tracks)
            for (auto& lane : track.lanes)
                for (auto& point : lane.points)
                    if (point.beat >= atBeat)
                        point.beat += lengthBeats;
        for (auto& marker : markers)
            if (marker.beat >= atBeat)
                marker.beat += lengthBeats;
        for (auto& placement : placements)
            if (placement.startBeat >= atBeat)
                placement.startBeat += lengthBeats;
        if (finishesSectionEdit)
            finishSectionEdit();
    });
    return true;
}

bool TimelineDoc::placementOverlaps(double startBeat, double endBeat) const {
    constexpr double kEpsilon = 1e-9;
    const auto overlaps = [&](double start, double end) {
        return start < endBeat - kEpsilon && startBeat + kEpsilon < end;
    };
    if (std::any_of(placements.begin(), placements.end(), [&](const SectionPlacement& p) {
            return overlaps(p.startBeat, p.startBeat + sectionLength(p.section));
        }))
        return true;
    for (const auto& track : tracks)
        for (const auto& clip : track.clips)
            if (overlaps(clip.startBeat, clip.startBeat + clip.lengthBeats))
                return true;
    return false;
}

// The make-room step of placing or moving a section whose span is [atBeat, atBeat + length): everything from there on
// moves later by `length` when another section or any clip overlaps the span (the strip's
// sectionstrip::planGroupDrop opens room on the same condition, so the preview is the commit); a span nothing overlaps
// opens nothing.
void TimelineDoc::openRoomAt(double atBeat, double length, const SongTempo& song) {
    if (placementOverlaps(atBeat, atBeat + length))
        insertTime(atBeat, length, song);
}

bool TimelineDoc::deleteTime(double startBeat, double endBeat, const SongTempo& song) {
    return deleteTimeSteps(startBeat, endBeat, song, false);
}

// `finishesSectionEdit`: deleting a placement's bars is a section edit of its own, finished by the last step here.
bool TimelineDoc::deleteTimeSteps(double startBeat, double endBeat, const SongTempo& song, bool finishesSectionEdit) {
    if (!isValidSpan(startBeat, endBeat) || !isFinitePositive(song.secondsPerBeat))
        return false;
    if (refuseTimeEdit())
        return false;

    SectionEditScope scope(*this);
    if (finishesSectionEdit)
        beginSectionEdit();
    const double gap = endBeat - startBeat;
    applyMutation([&] { removePlacementsOverlapping(startBeat, endBeat, {}); });
    deleteRowRange(allRows(), startBeat, endBeat, true, song);

    applyMutation([&] {
        for (auto& track : tracks)
            for (auto& lane : track.lanes) {
                auto& pts = lane.points;
                pts.erase(std::remove_if(pts.begin(), pts.end(),
                                         [&](const AutomationLane::Breakpoint& p) {
                                             return p.beat >= startBeat && p.beat < endBeat;
                                         }),
                          pts.end());
                for (auto& point : pts)
                    if (point.beat >= endBeat)
                        point.beat -= gap;
            }
        markers.erase(std::remove_if(markers.begin(), markers.end(),
                                     [&](const Marker& m) { return m.beat >= startBeat && m.beat < endBeat; }),
                      markers.end());
        for (auto& marker : markers)
            if (marker.beat >= endBeat)
                marker.beat -= gap;
        for (auto& placement : placements)
            if (placement.startBeat >= endBeat)
                placement.startBeat -= gap;
        if (finishesSectionEdit)
            finishSectionEdit();
    });
    return true;
}

// Ends the section edit with the notification of the step running now: the strip and the clip lane diff against the
// state before the op's first step, never against the states between its steps.
void TimelineDoc::finishSectionEdit() noexcept {
    if (!sectionEditOpen)
        return;
    sectionEditOpen = false;
    ++sectionEditCount;
}

// ------------------------------------------------------------------ sections --

SectionId TimelineDoc::makeSection(double startBeat, double endBeat, const juce::String& name, juce::uint32 colourArgb,
                                   const SongTempo& song) {
    if (!isValidSpan(startBeat, endBeat) || !isFinitePositive(song.secondsPerBeat) || !isValidSectionName(name))
        return {};
    if (static_cast<int>(sections.size()) >= kMaxSections || static_cast<int>(placements.size()) >= kMaxPlacements)
        return {};
    for (const auto& placement : placements)
        if (startBeat < placement.startBeat + sectionLength(placement.section) && placement.startBeat < endBeat)
            return {};

    SectionEditScope scope(*this);
    splitClipsAtRangeEdges(trackIds(false), startBeat, endBeat, song);
    return applyMutation([&] {
        Section section;
        section.id = SectionId{nextSectionId++};
        section.name = name.trim();
        section.colourArgb = colourArgb;
        section.lengthBeats = endBeat - startBeat;
        sections.push_back(section);
        insertPlacementSorted({PlacementId{nextSectionId++}, section.id, startBeat});
        return section.id;
    });
}

PlacementId TimelineDoc::placeSection(SectionId id, double atBeat, SectionDropMode mode, const SongTempo& song,
                                      int letter) {
    const auto ids = placementsOf(id);
    if (ids.empty() || !isFiniteAtOrAfterZero(atBeat) || !isFinitePositive(song.secondsPerBeat) ||
        static_cast<int>(placements.size()) >= kMaxPlacements || getVariation(id, letter) == nullptr)
        return {};
    if (refuseTimeEdit())
        return {};

    const double length = sectionLength(id);
    const auto content = variationContent(*getSection(id), letter);

    SectionEditScope scope(*this);
    beginSectionEdit();
    if (mode == SectionDropMode::MakeRoom) {
        openRoomAt(atBeat, length, song);
    } else {
        applyMutation([&] { removePlacementsOverlapping(atBeat, atBeat + length, {}); });
        deleteRange(trackIds(true), atBeat, atBeat + length, false, song);
        applyMutation([&] { eraseLanePoints(atBeat, atBeat + length); });
    }
    return applyMutation([&] {
        const PlacementId placementId{nextSectionId++};
        insertPlacementSorted({placementId, id, atBeat, letter});
        stampContent(content, atBeat, length);
        finishSectionEdit();
        return placementId;
    });
}

bool TimelineDoc::movePlacement(PlacementId id, double newStartBeat, SectionDropMode mode, const SongTempo& song) {
    const auto* found = getPlacement(id);
    if (found == nullptr || !isFiniteAtOrAfterZero(newStartBeat) || !isFinitePositive(song.secondsPerBeat))
        return false;
    if (found->startBeat == newStartBeat)
        return true;
    if (refuseTimeEdit())
        return false;

    const SectionPlacement old = *found;
    const double length = sectionLength(old.section);
    const double oldEnd = old.startBeat + length;

    // `newStartBeat` is the start the block has AFTER the move, in the layout the user sees while dragging (the strip's
    // sectionstrip::planSectionDrop): with make-room its old bars close up first, so a later target is already counted
    // without them.
    SectionEditScope scope(*this);
    beginSectionEdit();
    cutTakesAtEdges(*this, old.startBeat, oldEnd, song);
    const auto content = contentOf(old.startBeat, length);
    const double target = newStartBeat;
    if (mode == SectionDropMode::MakeRoom) {
        splitBeforeMoving(*this, target < old.startBeat ? target : target + length, song);
        deleteTime(old.startBeat, oldEnd, song); // takes the placement with it; the section stays alive
        insertTime(target, length, song);
    } else {
        deleteRowRange(allRows(), old.startBeat, oldEnd, false, song);
        applyMutation([&] {
            eraseLanePoints(old.startBeat, oldEnd);
            placements.erase(std::remove_if(placements.begin(), placements.end(),
                                            [&](const SectionPlacement& p) { return p.id == id; }),
                             placements.end());
            removePlacementsOverlapping(target, target + length, {});
        });
        deleteRowRange(allRows(), target, target + length, false, song);
        applyMutation([&] { eraseLanePoints(target, target + length); });
    }
    applyMutation([&] {
        insertPlacementSorted({id, old.section, target, old.variation});
        stampContent(content, target, length, true); // a moved clip keeps its id
        finishSectionEdit();
    });
    return true;
}

namespace {

// The placements `ids` name, in time order, without repeats; empty when any id is unknown.
std::vector<SectionPlacement> placementsInTimeOrder(const TimelineDoc& doc, const std::vector<PlacementId>& ids) {
    std::vector<SectionPlacement> out;
    for (const auto id : ids) {
        const auto* placement = doc.getPlacement(id);
        if (placement == nullptr)
            return {};
        if (std::none_of(out.begin(), out.end(), [id](const SectionPlacement& p) { return p.id == id; }))
            out.push_back(*placement);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const SectionPlacement& a, const SectionPlacement& b) { return a.startBeat < b.startBeat; });
    return out;
}

} // namespace

// The make-room move of a group: the span from the first member's start to the last member's end leaves (every later
// bar closes up by the span) and opens again at `landingBeat`, and everything that sat in it, the members, the
// sections between them, loose clips, lane points and markers outside the members' own bars, is put back at the same
// distance from the span's start. The layout with the span taken out is the same wherever the group sits, so the move
// is reversible. A marker inside a member's bars goes, as in a single move.
bool TimelineDoc::moveSpanTogether(const std::vector<SectionPlacement>& members, double landingBeat,
                                   const SongTempo& song) {
    const double firstStart = members.front().startBeat;
    double end = firstStart;
    for (const auto& member : members)
        end = std::max(end, member.startBeat + sectionLength(member.section));
    const double span = end - firstStart;
    const auto inMember = [&](double beat) {
        return std::any_of(members.begin(), members.end(), [&](const SectionPlacement& m) {
            return beat >= m.startBeat && beat < m.startBeat + sectionLength(m.section);
        });
    };
    constexpr double kEpsilon = 1e-9;
    std::vector<SectionPlacement> inSpan; // the members and the sections between them
    for (const auto& placement : placements)
        if (placement.startBeat >= firstStart - kEpsilon && placement.startBeat < end - kEpsilon)
            inSpan.push_back(placement);
    std::vector<Marker> between;
    for (const auto& marker : markers)
        if (marker.beat >= firstStart && marker.beat < end && !inMember(marker.beat))
            between.push_back(marker);

    SectionEditScope scope(*this);
    beginSectionEdit();
    cutTakesAtEdges(*this, firstStart, end, song);
    const auto content = contentOf(firstStart, span);
    splitBeforeMoving(*this, landingBeat < firstStart ? landingBeat : landingBeat + span, song);
    deleteTime(firstStart, end, song); // takes every placement in the span with it; the sections stay alive
    insertTime(landingBeat, span, song);
    applyMutation([&] {
        for (const auto& placement : inSpan)
            insertPlacementSorted({placement.id, placement.section, landingBeat + (placement.startBeat - firstStart),
                                   placement.variation});
        stampContent(content, landingBeat, span, true); // a moved clip keeps its id
        for (auto marker : between) {
            marker.beat += landingBeat - firstStart;
            markers.insert(std::lower_bound(markers.begin(), markers.end(), marker, markerLess), marker);
        }
        finishSectionEdit();
    });
    return true;
}

// The group form of movePlacement, and with one id exactly it. `landingBeat` is the group's start after the move in
// the layout the strip shows while dragging (sectionstrip::planGroupDrop): with make-room the group's whole span
// (first start to last end) is taken out and put back at the landing with everything in it, the sections between the
// members and their music included (moveSpanTogether), so a drop at the group's own start changes nothing and a move
// away and back restores the song. Cover clears every member's old bars, then each member's landed place (not the gaps
// between them), and stamps the members over it.
bool TimelineDoc::movePlacementsTogether(const std::vector<PlacementId>& ids, double landingBeat, SectionDropMode mode,
                                         const SongTempo& song) {
    const auto members = placementsInTimeOrder(*this, ids);
    if (members.empty() || !isFiniteAtOrAfterZero(landingBeat) || !isFinitePositive(song.secondsPerBeat))
        return false;
    if (members.size() == 1)
        return movePlacement(members.front().id, landingBeat, mode, song);
    if (members.front().startBeat == landingBeat)
        return true;
    if (refuseTimeEdit())
        return false;
    if (mode == SectionDropMode::MakeRoom)
        return moveSpanTogether(members, landingBeat, song);

    SectionEditScope scope(*this);
    beginSectionEdit();
    std::vector<PlacementContent> contents;
    const double firstStart = members.front().startBeat;
    for (const auto& member : members)
        cutTakesAtEdges(*this, member.startBeat, member.startBeat + sectionLength(member.section), song);
    for (const auto& member : members)
        contents.push_back(contentOf(member.startBeat, sectionLength(member.section)));

    for (const auto& member : members) {
        const double end = member.startBeat + sectionLength(member.section);
        deleteRowRange(allRows(), member.startBeat, end, false, song);
        applyMutation([&] {
            eraseLanePoints(member.startBeat, end);
            placements.erase(std::remove_if(placements.begin(), placements.end(),
                                            [&](const SectionPlacement& p) { return p.id == member.id; }),
                             placements.end());
        });
    }
    for (const auto& member : members) {
        const double from = landingBeat + (member.startBeat - firstStart);
        const double to = from + sectionLength(member.section);
        applyMutation([&] { removePlacementsOverlapping(from, to, {}); });
        deleteRowRange(allRows(), from, to, false, song);
        applyMutation([&] { eraseLanePoints(from, to); });
    }
    applyMutation([&] {
        for (std::size_t i = 0; i < members.size(); ++i) {
            const double length = sectionLength(members[i].section);
            const double at = landingBeat + (members[i].startBeat - firstStart);
            insertPlacementSorted({members[i].id, members[i].section, at, members[i].variation});
            stampContent(contents[i], at, length, true);
        }
        finishSectionEdit();
    });
    return true;
}

// The group form of placeSection, and with one id exactly it. Each section's music is read before anything changes, so
// a copy that covers another member's original still places the music that original had. The copies keep the members'
// distances from the group's left edge: make-room opens the group's span (first start to last end) once, cover clears
// each copy's own place and leaves what sits between them.
std::vector<PlacementId> TimelineDoc::placeSectionsTogether(const std::vector<PlacementId>& ids, double atBeat,
                                                            SectionDropMode mode, const SongTempo& song) {
    const auto members = placementsInTimeOrder(*this, ids);
    if (members.empty() || !isFiniteAtOrAfterZero(atBeat) || !isFinitePositive(song.secondsPerBeat) ||
        static_cast<int>(placements.size() + members.size()) > kMaxPlacements)
        return {};
    if (refuseTimeEdit())
        return {};
    if (members.size() == 1) {
        const auto placed = placeSection(members.front().section, atBeat, mode, song);
        return placed.isValid() ? std::vector<PlacementId>{placed} : std::vector<PlacementId>{};
    }

    std::vector<PlacementContent> contents;
    const double firstStart = members.front().startBeat;
    double span = 0.0;
    for (const auto& member : members) {
        contents.push_back(variationContent(*getSection(member.section), 0));
        span = std::max(span, member.startBeat + sectionLength(member.section) - firstStart);
    }

    SectionEditScope scope(*this);
    beginSectionEdit();
    if (mode == SectionDropMode::MakeRoom) {
        openRoomAt(atBeat, span, song);
    } else {
        for (const auto& member : members) {
            const double from = atBeat + (member.startBeat - firstStart);
            const double to = from + sectionLength(member.section);
            applyMutation([&] { removePlacementsOverlapping(from, to, {}); });
            deleteRange(trackIds(true), from, to, false, song);
            applyMutation([&] { eraseLanePoints(from, to); });
        }
    }
    return applyMutation([&] {
        std::vector<PlacementId> placed;
        for (std::size_t i = 0; i < members.size(); ++i) {
            const double length = sectionLength(members[i].section);
            const double at = atBeat + (members[i].startBeat - firstStart);
            const PlacementId placementId{nextSectionId++};
            insertPlacementSorted({placementId, members[i].section, at, 0});
            stampContent(contents[i], at, length);
            placed.push_back(placementId);
        }
        finishSectionEdit();
        return placed;
    });
}

bool TimelineDoc::removePlacementKeepMusic(PlacementId id) {
    if (getPlacement(id) == nullptr)
        return false;
    return applyMutation([&] {
        placements.erase(
            std::remove_if(placements.begin(), placements.end(), [&](const SectionPlacement& p) { return p.id == id; }),
            placements.end());
        return true;
    });
}

bool TimelineDoc::deletePlacementAndBars(PlacementId id, const SongTempo& song) {
    const auto* placement = getPlacement(id);
    if (placement == nullptr || !isFinitePositive(song.secondsPerBeat))
        return false;
    if (refuseTimeEdit())
        return false; // before beginSectionEdit, which the two refused steps would leave open
    const double start = placement->startBeat;
    const double end = start + sectionLength(placement->section);

    // The run closing up: the placements chained from the deleted block's end, each starting where the run so far ends.
    constexpr double kEpsilon = 1e-9;
    double runEnd = end;
    for (const auto& next : placements)
        if (next.id != id && next.startBeat >= end - kEpsilon && next.startBeat <= runEnd + kEpsilon)
            runEnd = std::max(runEnd, next.startBeat + sectionLength(next.section));

    // Everything after the bars shifts left, then everything from the run's old end on shifts back: only the run moved.
    SectionEditScope scope(*this);
    beginSectionEdit();
    splitBeforeMoving(*this, runEnd, song);
    deleteTimeSteps(start, end, song, false);
    return insertTimeSteps(runEnd - (end - start), end - start, song, true);
}

SectionId TimelineDoc::makePlacementUnique(PlacementId id, const juce::String& newName, juce::uint32 newColourArgb) {
    const auto* placement = getPlacement(id);
    if (placement == nullptr || !isValidSectionName(newName) || static_cast<int>(sections.size()) >= kMaxSections)
        return {};
    if (placementsOf(placement->section).size() < 2)
        return {};
    return applyMutation([&] {
        Section section;
        section.id = SectionId{nextSectionId++};
        section.name = newName.trim();
        section.colourArgb = newColourArgb;
        section.lengthBeats = sectionLength(placement->section);
        sections.push_back(section);
        storedStale.insert(section.id.value); // its A is what the placement plays now
        for (auto& p : placements)
            if (p.id == id) {
                p.section = section.id;
                p.variation = 0;
            }
        return section.id;
    });
}

bool TimelineDoc::renameSection(SectionId id, const juce::String& name) {
    auto it = std::find_if(sections.begin(), sections.end(), [&](const Section& s) { return s.id == id; });
    if (it == sections.end() || !isValidSectionName(name))
        return false;
    if (it->name == name.trim())
        return true;
    return applyMutation([&] {
        it->name = name.trim();
        return true;
    });
}

bool TimelineDoc::setSectionColour(SectionId id, juce::uint32 colourArgb) {
    auto it = std::find_if(sections.begin(), sections.end(), [&](const Section& s) { return s.id == id; });
    if (it == sections.end())
        return false;
    if (it->colourArgb == colourArgb)
        return true;
    return applyMutation([&] {
        it->colourArgb = colourArgb;
        return true;
    });
}

int TimelineDoc::makeSectionsFromMarkers(double endBeat, const std::function<juce::uint32(int index)>& colourFor,
                                         const SongTempo& song) {
    if (!std::isfinite(endBeat) || !isFinitePositive(song.secondsPerBeat))
        return 0;

    struct Span {
        double start;
        double end;
        juce::String text;
    };
    std::vector<Span> spans;
    for (size_t i = 0; i < markers.size(); ++i) {
        const double end = i + 1 < markers.size() ? markers[i + 1].beat : endBeat;
        const double start = markers[i].beat;
        if (end - start <= 0.0)
            continue;
        bool overlaps = false;
        for (const auto& placement : placements)
            overlaps |= start < placement.startBeat + sectionLength(placement.section) && placement.startBeat < end;
        if (!overlaps)
            spans.push_back({start, end, markers[i].text.trim()});
    }

    SectionEditScope scope(*this);
    for (const auto& span : spans)
        splitClipsAtRangeEdges(trackIds(false), span.start, span.end, song);

    int made = 0;
    std::map<juce::String, std::vector<SectionId>> createdByText;
    for (const auto& span : spans) {
        if (static_cast<int>(placements.size()) >= kMaxPlacements)
            break;
        const double length = span.end - span.start;
        const auto content = contentOf(span.start, length);

        SectionId target;
        auto& candidates = createdByText[span.text];
        for (const auto candidate : candidates) {
            const auto first = getPlacement(placementsOf(candidate).front());
            if (sectionLength(candidate) == length &&
                samePlacementContent(content, contentOf(first->startBeat, length))) {
                target = candidate;
                break;
            }
        }
        if (!target.isValid()) {
            if (static_cast<int>(sections.size()) >= kMaxSections)
                break;
            const int ordinal = static_cast<int>(candidates.size()) + 1;
            juce::String name = span.text.isEmpty() ? "Section " + juce::String(static_cast<int>(sections.size()) + 1)
                                                    : span.text.substring(0, kMaxMarkerTextLength - 8);
            if (span.text.isNotEmpty() && ordinal > 1)
                name += " " + juce::String(ordinal);
            applyMutation([&] {
                Section section;
                section.id = SectionId{nextSectionId++};
                section.name = name;
                section.colourArgb = colourFor ? colourFor(static_cast<int>(sections.size())) : section.colourArgb;
                section.lengthBeats = length;
                sections.push_back(section);
                target = section.id;
            });
            candidates.push_back(target);
        }
        applyMutation([&] { insertPlacementSorted({PlacementId{nextSectionId++}, target, span.start}); });
        ++made;
    }
    return made;
}

} // namespace synth
