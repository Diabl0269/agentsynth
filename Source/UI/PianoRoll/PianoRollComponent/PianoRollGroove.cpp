// PianoRollComponent: the Groove chip: quantise with swing, timing drift or another clip's feel. The class itself is
// declared in PianoRollComponent.h; the maths is Timeline/GrooveMath.h.
//
// The chip and Shift+Q open one panel under the chip (UI/PianoRoll/Groove/GroovePanel.h). While it is open the notes'
// new places are drawn as dashed ghosts and played (UI/PianoRoll/SoundPreview.h), and nothing in the document changes.
// Apply writes them as ONE undo step. All three use the one list GrooveState::moves, worked out once per change, so
// what is seen, heard and applied cannot disagree; for drift that takes one random draw per note, made when the panel
// opens. Unlike the drum machine's swing and humanise fields the result is written into the notes, because the user
// asked for it here (the clip's own swing and humanise are never touched).

#include "AppUndoManager.h"
#include "PianoRollComponent.h"
#include "PianoRollFixes.h"
#include "PianoRollGrooveState.h"
#include "PianoRollInternal.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/GrooveMath.h"
#include "UI/Layout/PopupHost.h"
#include "UI/PianoRoll/NoteGlide.h"
#include "UI/PianoRoll/SoundPreview.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

using namespace synth::ui::detail;

GrooveState::GrooveState(juce::Component& roll)
    : popover(std::make_unique<PopoverSlot>())
    , ghosts(roll) {}
GrooveState::~GrooveState() = default;
GroovePanel* GrooveState::panel() const { return dynamic_cast<GroovePanel*>(popover->content()); }

namespace {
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

void moveNotes(synth::TimelineDoc& doc, const NoteMoves& moves) {
    for (const auto& [id, start] : moves)
        if (const auto* note = doc.getNote(id))
            doc.moveNote(id, start, note->pitch);
}
} // namespace

std::map<synth::NoteId, double> PianoRollComponent::drawDriftUnits() {
    std::map<synth::NoteId, double> units;
    if (const auto* clip = doc_ != nullptr ? doc_->getClip(clipId_) : nullptr)
        for (const auto& note : clip->notes)
            units[note.id] = humanizeRandom_.nextDouble() * 2.0 - 1.0;
    return units;
}

NoteMoves PianoRollComponent::grooveMoves(double swingPercent, double driftPercent, synth::ClipId feelFrom,
                                          double amountPercent,
                                          const std::map<synth::NoteId, double>& noteUnits) const {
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
        const auto unit = noteUnits.find(id);
        units.push_back(unit != noteUnits.end() ? unit->second : 0.0);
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
    const auto moves = grooveMoves(swingPercent, driftPercent, feelFrom, amountPercent, drawDriftUnits());
    commitGlidingEdit([this, moves] { moveNotes(*doc_, moves); });
    return !moves.empty();
}

namespace {
// What the panel says about the clip and offers for it. `sources` are the clips behind GrooveOffer::sources.
GrooveOffer offerFor(const synth::TimelineDoc& doc, const std::vector<FeelSource>& sources, const juce::String& grid,
                     const PianoRollFixes& fixes) {
    GrooveOffer offer;
    offer.grid = grid;
    for (const auto& source : sources) {
        const auto* clip = doc.getClip(source.id);
        offer.sources.push_back({source.label, clip != nullptr ? describeFeel(*clip) : juce::String()});
    }
    offer.sound = fixes.isPreviewSoundOn();
    offer.silentReason = fixes.whySilent();
    return offer;
}
} // namespace

bool PianoRollComponent::showGroovePanel() {
    if (!isQuantiseEnabled()) {
        fixes_->sayWhyNothingHappened(PianoRollFixes::Needs::Grid);
        return false;
    }
    if (groove_ == nullptr)
        groove_ = std::make_unique<GrooveState>(*this);
    fixes_->closeAmountPanel(); // one panel plays at a time
    const auto sources = feelSources(*doc_, clipId_);
    std::vector<synth::ClipId> ids;
    for (const auto& source : sources)
        ids.push_back(source.id);
    juce::Component::SafePointer<PianoRollComponent> safe(this);
    const auto offerMoves = [safe, ids](const GrooveChoice& choice) {
        auto& state = *safe->groove_;
        state.choice = choice;
        state.source = choice.source < (int)ids.size() ? ids[(std::size_t)choice.source] : synth::ClipId{};
        const double amount = choice.amount();
        switch (choice.mode) {
        case GrooveMode::Swing:
            state.moves = safe->grooveMoves(amount, 0.0, {}, 100.0, {});
            break;
        case GrooveMode::Drift:
            state.moves = safe->grooveMoves(0.0, amount, {}, 100.0, state.units);
            break;
        case GrooveMode::Feel:
            state.moves = safe->grooveMoves(0.0, 0.0, state.source, amount, {});
            break;
        }
        state.ghosts.show(state.moves);
        return [moves = state.moves](synth::TimelineDoc& doc) { moveNotes(doc, moves); };
    };
    PopoverOptions options;
    options.escapeFocus = this;
    const auto result = groove_->popover->open(
        [&] {
            auto choice = groove_->choice;
            const auto last = std::find(ids.begin(), ids.end(), groove_->source);
            choice.source = last != ids.end() ? (int)(last - ids.begin()) : 0;
            const auto grid = synth::groove::divisionName(viewState_.divisionBeatsRaw(currentBeatsPerBar()));
            auto panel = std::make_unique<GroovePanel>(offerFor(*doc_, sources, grid, *fixes_), choice);
            panel->onChanged = [safe, offerMoves](const GrooveChoice& now) {
                if (safe != nullptr)
                    safe->fixes_->sound().change(offerMoves(now));
            };
            panel->onSoundChanged = [safe](bool on) {
                if (safe != nullptr)
                    safe->fixes_->setPreviewSoundOn(on);
            };
            panel->onApply = [safe] {
                if (safe != nullptr)
                    safe->commitGlidingEdit([safe, moves = safe->groove_->moves] { moveNotes(*safe->doc_, moves); });
            };
            panel->onClose = [safe] {
                if (safe != nullptr)
                    safe->groove_->popover->closeReturningFocus();
                return safe != nullptr;
            };
            panel->onLeaving = [safe] {
                if (safe == nullptr)
                    return;
                safe->fixes_->sound().end();
                safe->groove_->moves.clear();
                safe->groove_->ghosts.show({});
            };
            return panel;
        },
        localAreaToGlobal(menuAnchor(grooveButtonBounds_)), this, options);
    if (result != PopoverSlot::Result::Opened)
        return false;
    groove_->units = drawDriftUnits();
    fixes_->beginSound(offerMoves(groove_->panel()->choice()));
    return true;
}

// The ghosts: a dashed outline where each moving note will land (the note itself stays until Apply).
void PianoRollComponent::paintGrooveGhosts(juce::Graphics& g) {
    const auto* clip = groove_ != nullptr && doc_ != nullptr ? doc_->getClip(clipId_) : nullptr;
    if (clip == nullptr)
        return;
    const auto colour = synth::theme::themeOf(*this).colors.textPrimary;
    groove_->ghosts.forEach([&](synth::NoteId id, double start, float opacity) {
        const auto* note = doc_->getNote(id);
        if (note == nullptr)
            return;
        const auto rect = computeNoteRect(clip->startBeat + start, note->lengthBeats, note->pitch);
        if (rect.getRight() < 0 || rect.getX() > getWidth())
            return;
        g.setColour(colour.withAlpha(0.85f * opacity));
        paintDashedNote(g, rect.toFloat());
    });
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
