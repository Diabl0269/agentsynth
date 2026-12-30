#pragma once

// TimelineAudition.h -- hearing an edit before it is made: the audio thread plays a copy of the document with the edit
// in it, while the document stays as it is (docs/architecture/timeline.md#trying-an-edit-out).
#include <functional>
#include <memory>

namespace synth {

class TimelineDoc;
struct TimelineSnapshot;

/** An edit being tried out: it changes the document it is given. */
using TimelineEdit = std::function<void(TimelineDoc&)>;

/** What publishTimeline() hands over while `edit` lives: `build` of a copy of `doc` with the edit in it, carrying
 *  `own` (the snapshot of `doc` itself) for renders to a file. Just `own` when the edit is gone. */
std::unique_ptr<TimelineSnapshot>
snapshotWithAudition(std::unique_ptr<TimelineSnapshot> own, const TimelineDoc& doc,
                     const std::weak_ptr<const TimelineEdit>& edit,
                     const std::function<std::unique_ptr<TimelineSnapshot>(const TimelineDoc&)>& build);

} // namespace synth
