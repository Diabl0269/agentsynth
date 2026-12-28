// TimelineClipLaneFixes.cpp -- ClipFixMenu: Fix clip in the clip lanes (see the header).

#include "TimelineClipLaneFixes.h"

#include "AppUndoManager.h"
#include "TimelineClipLaneArea.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <set>

namespace synth::ui {

namespace {
namespace fix = synth::clipfix;

constexpr int kTipMs = 6000;

juce::String clipCount(int n, const char* kind) { return juce::String(n) + " " + kind + (n == 1 ? "clip" : "clips"); }
} // namespace

ClipFixMenu::ClipFixMenu(TimelineClipLaneArea& lane)
    : lane_(lane)
    , tip_(lane) {}

ClipFixMenu::~ClipFixMenu() { stopTimer(); }

bool ClipFixMenu::canFix(const synth::Clip& clip) const {
    return clip.assetRef.isEmpty() && !clip.notes.empty() && !(isDrumClip && isDrumClip(clip.id));
}

fix::Context ClipFixMenu::contextFor(const synth::Clip& clip) const {
    const auto* transport = lane_.transport_;
    return transport == nullptr
               ? fix::contextFor(clip, {}, nullptr)
               : fix::contextFor(clip, transport->getDocumentState().songKey, &transport->getTempoMap());
}

void ClipFixMenu::record(const std::function<void()>& mutate) {
    if (auto* undo = lane_.getUndoManager(); undo != nullptr)
        undo->recordTimelineChange(*lane_.doc_, mutate); // pushes no step when nothing changed
    else
        mutate();
}

// Greyed, not hidden, on a clip with nothing to fix by its kind (drums, no notes); an audio clip has Convert instead.
void ClipFixMenu::addFixItem(juce::PopupMenu& menu, synth::ClipId clicked) {
    const auto* doc = lane_.doc_;
    const auto ids = lane_.clipsForMenuAction(clicked);
    const auto fixable = [&](synth::ClipId id) {
        const auto* clip = doc->getClip(id);
        return clip != nullptr && canFix(*clip);
    };
    if (ids.size() < 2) {
        if (const auto* clip = doc->getClip(clicked); clip == nullptr || clip->assetRef.isNotEmpty())
            return;
        juce::PopupMenu::Item item("Fix clip");
        item.setEnabled(fixable(clicked) && onFixClip != nullptr);
        item.action = [this, clicked] { onFixClip(clicked); };
        menu.addItem(item);
        return;
    }
    juce::PopupMenu rows;
    const auto add = [&](const char* text, const fix::Fixes& fixes) {
        rows.addItem(text, [this, ids, fixes] { fixClips(ids, fixes); });
    };
    add("Clean up short notes", fix::kCleanUp);
    add("Fix octave jumps", fix::kOctaves);
    add("Quantise", fix::kGrid);
    rows.addSeparator();
    add("All fixes, and fit to key", fix::kAll);
    menu.addSubMenu("Fix " + clipCount((int)ids.size(), ""), rows, std::any_of(ids.begin(), ids.end(), fixable));
}

void ClipFixMenu::addOriginalItem(juce::PopupMenu& menu, synth::ClipId clicked) {
    const auto* clip = lane_.doc_->getClip(clicked);
    if (clip == nullptr || clip->assetRef.isNotEmpty())
        return;
    juce::PopupMenu::Item item("Back to original take");
    item.setEnabled(!fix::planOriginal(*clip).empty());
    item.action = [this, clicked] { backToOriginal(clicked); };
    menu.addItem(item);
}

bool ClipFixMenu::backToOriginal(synth::ClipId id) {
    auto* doc = lane_.doc_;
    const auto* clip = doc != nullptr ? doc->getClip(id) : nullptr;
    if (clip == nullptr || TrackFreezeUi::refuseClipEdit(lane_.freezeUi_, *doc, id))
        return false;
    const auto plan = fix::planOriginal(*clip);
    if (plan.empty())
        return false;
    record([&] { fix::apply(*doc, id, plan); });
    lane_.repaint();
    return true;
}

// Each plan is made just before it is written, inside the step: a link group's first clip changes the notes of the
// others, which then only count.
void ClipFixMenu::fixClips(const std::vector<synth::ClipId>& ids, const fix::Fixes& fixes) {
    auto* doc = lane_.doc_;
    if (doc == nullptr)
        return;
    int fixed = 0, drums = 0, audio = 0, frozen = 0, editedNotes = 0;
    record([&] {
        std::set<std::int64_t> doneGroups, changedGroups;
        for (const auto id : ids) {
            const auto* clip = doc->getClip(id);
            if (clip == nullptr)
                continue;
            if (clip->assetRef.isNotEmpty()) {
                ++audio;
            } else if (isDrumClip && isDrumClip(id)) {
                ++drums;
            } else if (TrackFreezeUi::isClipFrozenForUi(*doc, id)) {
                ++frozen;
            } else if (const auto group = clip->linkGroup; group != 0 && !doneGroups.insert(group).second) {
                fixed += (int)changedGroups.count(group);
            } else {
                const auto plan = fix::plan(*clip, fixes, contextFor(*clip));
                editedNotes += plan.skipped;
                if (fix::apply(*doc, id, plan)) {
                    ++fixed;
                    if (group != 0)
                        changedGroups.insert(group);
                }
            }
        }
    });
    lane_.repaint();
    if (!onMessage)
        return;
    juce::StringArray skipped;
    if (drums > 0)
        skipped.add(clipCount(drums, "drum "));
    if (audio > 0)
        skipped.add(clipCount(audio, "audio "));
    if (frozen > 0)
        skipped.add(clipCount(frozen, "frozen "));
    juce::String text = fixed > 0 ? "Fixed " + clipCount(fixed, "") + "." : juce::String("Nothing to fix.");
    if (!skipped.isEmpty())
        text << " Skipped " << skipped.joinIntoString(", ") << ".";
    if (editedNotes > 0)
        text << (editedNotes == 1 ? juce::String(" 1 note you edited stays as it is.")
                                  : " " + juce::String(editedNotes) + " notes you edited stay as they are.");
    onMessage(text);
}

// The middle of the clip's visible part, at its top edge; empty when none of it shows.
std::optional<juce::Point<float>> ClipFixMenu::anchorOf(synth::ClipId id) const {
    const auto shown = lane_.getDrawnClipRectForTest(id).getIntersection(lane_.getLocalBounds());
    if (shown.isEmpty())
        return std::nullopt;
    return juce::Point<float>((float)shown.getCentreX(), (float)shown.getY() + 4.0f);
}

bool ClipFixMenu::sayAt(synth::ClipId id, const juce::String& text) {
    const auto anchor = anchorOf(id);
    if (!anchor.has_value())
        return false;
    tipClip_ = id;
    tip_.show(*anchor, text);
    startTimer(kTipMs);
    return true;
}

void ClipFixMenu::timerCallback() {
    stopTimer();
    tip_.hide();
}

void ClipFixMenu::setWaiting(synth::ClipId id, bool functionsOnly) {
    takeWaiting(id);
    waiting_.push_back({id, functionsOnly});
}

std::optional<bool> ClipFixMenu::takeWaiting(synth::ClipId id) {
    const auto found = std::find_if(waiting_.begin(), waiting_.end(), [id](const Waiting& w) { return w.clip == id; });
    if (found == waiting_.end())
        return std::nullopt;
    const bool functionsOnly = found->functionsOnly;
    waiting_.erase(found);
    if (tipClip_ == id)
        timerCallback(); // the tip did its job
    return functionsOnly;
}

void ClipFixMenu::paint(juce::Graphics& g) {
    if (const auto anchor = anchorOf(tipClip_))
        tip_.moveAnchor(*anchor);
    else
        return; // its clip went or scrolled away
    tip_.paint(g);
}

} // namespace synth::ui
