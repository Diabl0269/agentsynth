#include "TimelineAudition.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"

namespace synth {

// The copy goes through the document's own save format: ids are kept, and no listener comes along, so the edit on the
// copy notifies nobody and leaves no undo step. Both snapshots travel as one object, because which of the two is heard
// is the audio thread's choice per block (AudioEngine::renderPass): a render to a file that starts, or is already
// running, while an edit is tried out reads the document's own, and the edit is heard again by itself afterwards.
std::unique_ptr<TimelineSnapshot>
snapshotWithAudition(std::unique_ptr<TimelineSnapshot> own, const TimelineDoc& doc,
                     const std::weak_ptr<const TimelineEdit>& edit,
                     const std::function<std::unique_ptr<TimelineSnapshot>(const TimelineDoc&)>& build) {
    const auto live = edit.lock();
    if (live == nullptr || !*live)
        return own;
    TimelineDoc tried;
    if (!tried.fromVar(doc.toVar()))
        return own;
    (*live)(tried);
    auto heard = build(tried);
    heard->revision = own->revision;
    heard->withoutAudition = std::move(own);
    return heard;
}

} // namespace synth
