// PianoRollComponent — the Groove chip: quantise with swing, timing drift or another clip's feel. The class itself is
// declared in PianoRollComponent.h; the maths is Timeline/GrooveMath.h.
//
// A pick snaps the selected notes (every note when none is selected) and then applies the groove, as ONE undo step. The
// maths is the same swing and humanise scale the drum machine's fields use; unlike those fields the result is written
// into the notes, because the user asked for it here (the clip's own swing and humanise are never touched).
// "Feel of another clip" opens a small panel under the chip (UI/PianoRoll/GrooveFeelPanel.h): which clip, what copying
// it will do, an Amount, and dashed ghosts in the roll of where the notes will land. The preview and the edit call the
// same grooveMoves(), so they cannot disagree.

#include "AppUndoManager.h"
#include "PianoRollComponent.h"
#include "PianoRollGrooveState.h"
#include "PianoRollInternal.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/GrooveMath.h"
#include "UI/Layout/PopupHost.h"
#include "UI/PianoRoll/GrooveFeelPanel.h"
#include "UI/PianoRoll/NoteGlide.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

using namespace synth::ui::detail;

GrooveState::GrooveState()
    : popover(std::make_unique<PopoverSlot>()) {}
GrooveState::~GrooveState() = default;
juce::Component* GrooveState::panel() const { return popover->content(); }

namespace {
constexpr int kSwingBase = 1000; // menu ids: swing percent, drift percent, then the Feel panel
constexpr int kDriftBase = 2000;
constexpr int kFeelPanelId = 3000;
constexpr int kSwingChoices[] = {20, 40, 60, 80, 100};
constexpr int kDriftChoices[] = {25, 50, 100};

struct FeelSource {
    synth::ClipId id;
    juce::String label;
};

// The other clips with notes, labelled "track: clip". Clips linked to the open one share its notes, so they are left
// out.
std::vector<FeelSource> feelSources(const synth::TimelineDoc& doc, synth::ClipId openClip) {
    std::vector<FeelSource> sources;
    const auto* open = doc.getClip(openClip);
    for (const auto& track : doc.getTracks())
        for (const auto& clip : track.clips) {
            if (clip.id == openClip || clip.notes.empty())
                continue;
            if (open != nullptr && open->linkGroup != 0 && clip.linkGroup == open->linkGroup)
                continue;
            sources.push_back({clip.id, track.name + ": " + clip.name});
        }
    return sources;
}

juce::String percentText(double share) { return juce::String((int)std::lround(share * 100.0)) + "%"; }

// What copying `clip`'s feel will do, in words a non-expert can follow: the grid it is read on and how far the notes
// sit from its lines.
juce::String describeFeel(const synth::Clip& clip) {
    const auto feel = synth::groove::feelOf(clip);
    if (feel.empty())
        return {};
    const auto name = synth::groove::divisionName(feel.grid);
    const bool triplet = name.size() > 0 && name.back() == 'T';
    double late = 0.0, early = 0.0;
    for (const double offset : feel.offsets) {
        late = std::max(late, offset / feel.grid);
        early = std::max(early, -offset / feel.grid);
    }
    juce::String text = "Notes snap to its " + juce::String(name) + (triplet ? " triplet" : "") + " grid";
    if (late >= 0.02)
        text += ", up to " + percentText(late) + " of a step late";
    if (early >= 0.02)
        text +=
            (late >= 0.02 ? " and " : ", up to ") + percentText(early) + (late >= 0.02 ? " early" : " of a step early");
    return text;
}
} // namespace

std::vector<std::pair<synth::NoteId, double>> PianoRollComponent::grooveMoves(double swingPercent, double driftPercent,
                                                                              synth::ClipId feelFrom,
                                                                              double amountPercent, bool draw) {
    std::vector<std::pair<synth::NoteId, double>> moves;
    const auto* clip = doc_ != nullptr ? doc_->getClip(clipId_) : nullptr;
    if (clip == nullptr)
        return moves;

    synth::groove::Feel feel;
    if (feelFrom.isValid())
        if (const auto* source = doc_->getClip(feelFrom))
            feel = synth::groove::feelOf(*source);

    synth::groove::Settings settings;
    settings.grid = viewState_.divisionBeatsRaw(currentBeatsPerBar());
    settings.swing = synth::groove::percentToSwing(juce::jlimit(0.0, 100.0, swingPercent));
    settings.drift = juce::jlimit(0.0, 100.0, driftPercent) / 100.0;
    settings.feel = feel.empty() ? nullptr : &feel;
    settings.amount = juce::jlimit(0.0, 100.0, amountPercent) / 100.0;

    std::vector<synth::NoteId> ids;
    std::vector<double> starts, units;
    for (const auto id : velocityTargetIds()) {
        const auto* note = doc_->getNote(id);
        if (note == nullptr)
            continue;
        ids.push_back(id);
        starts.push_back(note->startBeat);
        units.push_back(draw ? humanizeRandom_.nextDouble() * 2.0 - 1.0 : 0.0);
    }
    // Every new start is worked out before the first note moves: a move can sync a linked clip.
    const auto grooved = synth::groove::groovedStarts(starts, clip->lengthBeats, settings, units);
    for (std::size_t i = 0; i < ids.size(); ++i)
        if (grooved[i] != starts[i])
            moves.emplace_back(ids[i], grooved[i]);
    return moves;
}

bool PianoRollComponent::performGroove(double swingPercent, double driftPercent, synth::ClipId feelFrom,
                                       double amountPercent) {
    if (!isQuantiseEnabled())
        return false;
    const auto moves = grooveMoves(swingPercent, driftPercent, feelFrom, amountPercent, true);
    auto mutate = [this, moves] {
        for (const auto& [id, start] : moves)
            if (const auto* note = doc_->getNote(id))
                doc_->moveNote(id, start, note->pitch);
    };
    noteGlide_->arm();
    if (undoManager_ != nullptr)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    noteGlide_->settle(doc_->getClip(clipId_));
    repaint();
    return !moves.empty();
}

// Async (a mouse-down is still unwinding) and guarded by a SafePointer, since the roll can go away while it is open.
void PianoRollComponent::showGrooveMenu() {
    if (!isQuantiseEnabled())
        return;
    juce::PopupMenu menu;
    juce::PopupMenu swing, drift;
    // Swing and drift snap to the roll's grid first, so the menu says which grid that is (it used to hide it).
    const auto gridName = synth::groove::divisionName(viewState_.divisionBeatsRaw(currentBeatsPerBar()));
    if (!gridName.empty()) {
        swing.addSectionHeader("On the " + gridName + " grid");
        drift.addSectionHeader("On the " + gridName + " grid");
    }
    for (const int percent : kSwingChoices)
        swing.addItem(kSwingBase + percent, juce::String(percent) + "%");
    for (const int percent : kDriftChoices)
        drift.addItem(kDriftBase + percent, juce::String(percent) + "%");
    const bool anyFeel = !feelSources(*doc_, clipId_).empty();
    menu.addSubMenu("Swing", swing);
    menu.addSubMenu("Timing drift", drift);
    menu.addItem(kFeelPanelId, juce::String::fromUTF8("Feel of another clip\xE2\x80\xA6"), anyFeel);

    juce::Component::SafePointer<PianoRollComponent> safe(this);
    // Directly under the chip (it opens below the area it points at), as wide as the chip's group of rows needs.
    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetScreenArea(localAreaToGlobal(menuAnchor(grooveButtonBounds_)))
                           .withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards)
                           .withMinimumWidth(menuAnchor(grooveButtonBounds_).getWidth() + 120),
                       [safe](int result) {
                           if (safe == nullptr || result <= 0)
                               return;
                           if (result == kFeelPanelId)
                               safe->showFeelPanel();
                           else if (result >= kDriftBase)
                               safe->performGroove(0.0, result - kDriftBase);
                           else
                               safe->performGroove(result - kSwingBase, 0.0);
                       });
}

bool PianoRollComponent::showFeelPanel() {
    if (!isQuantiseEnabled())
        return false;
    if (groove_ == nullptr)
        groove_ = std::make_unique<GrooveState>();
    const auto sources = feelSources(*doc_, clipId_);
    if (sources.empty())
        return false;
    std::vector<GrooveFeelPanel::Source> shown;
    std::vector<synth::ClipId> ids;
    int selected = 0;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        const auto* clip = doc_->getClip(sources[i].id);
        shown.push_back({sources[i].label, clip != nullptr ? describeFeel(*clip) : juce::String()});
        ids.push_back(sources[i].id);
        if (sources[i].id == groove_->source)
            selected = (int)i;
    }

    juce::Component::SafePointer<PianoRollComponent> safe(this);
    const auto area = localAreaToGlobal(menuAnchor(grooveButtonBounds_));
    const auto result = groove_->popover->open(
        [&] {
            auto panel = std::make_unique<GrooveFeelPanel>(shown, selected, groove_->amountPercent);
            panel->onChanged = [safe, ids](int source, int amount) {
                if (safe == nullptr)
                    return;
                safe->groove_->source = ids[(std::size_t)source];
                safe->groove_->amountPercent = amount;
                safe->groove_->ghosts = safe->grooveMoves(0.0, 0.0, ids[(std::size_t)source], amount, false);
                safe->repaint();
            };
            panel->onApply = [safe, ids](int source, int amount) {
                if (safe == nullptr)
                    return;
                safe->groove_->source = ids[(std::size_t)source];
                safe->groove_->amountPercent = amount;
                safe->performGroove(0.0, 0.0, ids[(std::size_t)source], amount);
            };
            panel->onClosed = [safe] {
                if (safe == nullptr)
                    return;
                safe->groove_->ghosts.clear();
                safe->repaint();
            };
            return panel;
        },
        area, this);
    if (result != synth::ui::PopoverSlot::Result::Opened)
        return result == synth::ui::PopoverSlot::Result::ClosedIt;
    // The first ghosts show as the panel opens.
    groove_->ghosts = grooveMoves(0.0, 0.0, ids[(std::size_t)selected], groove_->amountPercent, false);
    groove_->source = ids[(std::size_t)selected];
    repaint();
    return true;
}

// The ghosts: a dashed outline where each moving note will land (the note itself stays until Apply).
void PianoRollComponent::paintGrooveGhosts(juce::Graphics& g) {
    if (groove_ == nullptr || groove_->ghosts.empty() || doc_ == nullptr)
        return;
    const auto* clip = doc_->getClip(clipId_);
    if (clip == nullptr)
        return;
    const auto colour = synth::theme::themeOf(*this).colors.textPrimary.withAlpha(0.85f);
    for (const auto& [id, start] : groove_->ghosts) {
        const auto* note = doc_->getNote(id);
        if (note == nullptr)
            continue;
        const auto rect = computeNoteRect(clip->startBeat + start, note->lengthBeats, note->pitch);
        if (rect.getRight() < 0 || rect.getX() > getWidth())
            continue;
        juce::Path outline;
        outline.addRoundedRectangle(rect.toFloat().reduced(0.5f, 1.0f), 2.0f);
        juce::Path dashed;
        const float dashes[] = {3.0f, 2.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour(colour);
        g.fillPath(dashed);
    }
}

juce::String PianoRollComponent::grooveTooltipText() const {
    const auto hint =
        shortcutHintFor(shortcuts_, "pianoRollQuantiseGroove", modKey('q', juce::ModifierKeys::shiftModifier));
    juce::String text = "Quantize with groove";
    if (hint.isNotEmpty())
        text += " (" + hint + ")";
    text += juce::String::fromUTF8(": snap to the grid, then add swing, a little random timing drift, or copy the feel "
                                   "of another clip. The selected notes, or all notes when nothing is selected");
    return text;
}

} // namespace synth::ui
