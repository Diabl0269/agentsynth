#include "TrackChannelLinkController.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroOwnerIndex.h"
#include "MacroSet.h"
#include "Mixer/PeakMeterLatch.h"
#include "Modules/ChannelStripModule.h"
#include "Plugin/Hosting/SwitchedOffPlugins.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>

namespace synth::ui {

namespace {
// The chip's last-resort label, when the strip is neither boxed in a macro nor fed by exactly one
// named track (docs/mixer/mixer.md#channels-follow-audio-not-tracks: a shared channel keeps its own
// independently-chosen name).
constexpr const char* kUnnamedChannel = "Channel";
} // namespace

TrackChannelLinkController::TrackChannelLinkController(AudioEngine& engine, synth::TimelineDoc& doc,
                                                       AppUndoManager& undo, GraphEditor& graphEditor)
    : engine_(engine)
    , doc_(doc)
    , undo_(undo)
    , graphEditor_(graphEditor) {
    installMacroRenameHook();
    installMacroColourHooks();
}

TrackChannelLinkController::~TrackChannelLinkController() {
    // The controller is destroyed with MainComponent, which owns the GraphEditor too -- but member
    // teardown order is not this class' to assume, so the hook is dropped explicitly rather than
    // left holding a `this` that is going away.
    auto& macroController = graphEditor_.getMacroController();
    macroController.recordMacroRenameHook = nullptr;
    macroController.makeMacroColourMirror = nullptr;
    macroController.recordMacroColourHook = nullptr;
}

juce::AudioProcessorGraph& TrackChannelLinkController::graph() const { return engine_.getGraph(); }

synth::MacroSet& TrackChannelLinkController::macros() const { return graphEditor_.getMacros(); }

synth::TrackChannelLinkInfo TrackChannelLinkController::resolve(synth::TrackId track) const {
    if (batchDepth_ > 0) {
        if (batchMap_ == nullptr)
            batchMap_ = std::make_unique<synth::TrackChannelLinkMap>(graph());
        return batchMap_->resolve(doc_, track);
    }
    return synth::resolveTrackChannelLink(graph(), doc_, track);
}

void TrackChannelLinkController::beginChannelLinkBatch() { ++batchDepth_; }

void TrackChannelLinkController::endChannelLinkBatch() {
    if (--batchDepth_ <= 0) {
        batchDepth_ = 0;
        batchMap_.reset(); // the graph may change again: never carry a snapshot past the batch
        batchOwners_.reset();
    }
}

ChannelStripModule* TrackChannelLinkController::stripFor(const synth::TrackChannelLinkInfo& info) const {
    auto* node = info.hasChannel ? graph().getNodeForId(info.stripId) : nullptr;
    return node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
}

const synth::Macro* TrackChannelLinkController::macroForStrip(const juce::String& stripUuid) const {
    // `stripUuid` is always a Channel Strip node's uuid (from TrackChannelLinkInfo), so the macro that directly holds
    // it IS a channel macro and nearestChannelMacro would return exactly that owner -- after an isChannelMacro scan of
    // every graph node per call, the other per-header graph walk of a timeline rebuild. Same answer, no scan.
    if (stripUuid.isEmpty())
        return nullptr;
    // Inside a batch every header asks this, and findByMember searches every macro's members: one member map serves
    // the batch instead (no macro is added or removed while a batch is open).
    if (batchDepth_ > 0) {
        if (batchOwners_ == nullptr)
            batchOwners_ = std::make_unique<synth::MacroOwnerIndex>(std::as_const(macros()));
        return batchOwners_->ownerOf(stripUuid);
    }
    return std::as_const(macros()).findByMember(stripUuid);
}

synth::TrackId TrackChannelLinkController::linkedTrackForMacro(const juce::String& macroId) const {
    const auto* macro = macros().find(macroId);
    if (macro == nullptr)
        return {};
    for (const auto& track : doc_.getTracks()) {
        const auto info = resolve(track.id);
        if (info.linked && macro->hasMember(info.stripUuid))
            return track.id;
    }
    return {};
}

const synth::Macro* TrackChannelLinkController::macroForTrack(const synth::Track& track) const {
    // Through the strip the track's audio reaches (not the track's own Track In node, which can sit outside the
    // macro hull when the track drives a shared instrument through a macro port). resolve() is empty for an
    // Automation track and for an unbound or orphaned one.
    const auto info = resolve(track.id);
    return info.hasChannel ? macroForStrip(info.stripUuid) : nullptr;
}

synth::TrackId TrackChannelLinkController::owningTrackForMacro(const juce::String& macroId) const {
    for (const auto& track : doc_.getTracks())
        if (const auto* macro = macroForTrack(track); macro != nullptr && macro->id == macroId)
            return track.id;
    return {};
}

// ---- Display ------------------------------------------------------------------------------

TrackChannelLinkSurface::ChannelInfo TrackChannelLinkController::getChannelInfo(synth::TrackId track) const {
    ChannelInfo out;
    const auto info = resolve(track);
    if (!info.hasChannel) {
        meterStripIds_.erase(track.value); // a track with no channel has nothing to meter or badge
        return out;
    }

    out.hasChannel = true;
    out.linked = info.linked;
    meterStripIds_[track.value] = info.stripId; // keeps the 15 Hz meter read off the graph walk
    // A channel's name IS its macro's name when it is boxed (the macro is the container,
    // docs/mixer/mixer.md#channels-follow-audio-not-tracks); otherwise the shared Core rule -- the one feeding track's
    // name, else the fallback.
    const auto* macro = macroForStrip(info.stripUuid);
    out.channelName = macro != nullptr && macro->name.isNotEmpty() ? macro->name
                      : batchMap_ != nullptr ? batchMap_->displayName(info.stripId, doc_, kUnnamedChannel)
                                             : synth::channelDisplayName(graph(), info.stripId, doc_, kUnnamedChannel);

    if (auto* strip = stripFor(info)) {
        out.channelMuted = strip->hasMuteParameter() && strip->isMuted();
        out.channelSoloed = strip->isSoloed();
        // Deliberately NOT populated from strip->takeMeterPeak() here. The strip's
        // TrackHeader latch slot is consume-on-read (PeakMeterLatch.h), and the shared 15 Hz tick
        // (getChannelMeterPeak() below) is that slot's ONE reader -- this call runs on a completely
        // different cadence (a doc/graph change, not a per-frame poll), so reading it here would
        // silently steal a peak the tick path was about to report. `meterPeak` stays at its default
        // (0.0f); nothing reads it (see the struct's own comment history) -- the chip's real value
        // always comes from getChannelMeterPeak().
    }
    return out;
}

float TrackChannelLinkController::getChannelMeterPeak(synth::TrackId track) const {
    // The tick path. No resolve() here on purpose (see the surface's contract): the id was resolved
    // by the last getChannelInfo(), and anything that could change it -- a doc edit, a graph change
    // -- already drives refreshFromDoc()/reconcileLinkedTracks(), both of which re-resolve.
    const auto it = meterStripIds_.find(track.value);
    if (it == meterStripIds_.end())
        return 0.0f;
    auto* node = graph().getNodeForId(it->second);
    auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
    if (strip == nullptr)
        return 0.0f;
    // The TrackHeader reader slot -- the ONE consumer of it (see getChannelInfo()'s own
    // comment above on why that method must never also read it).
    return std::max(strip->takeMeterPeak(synth::MeterReader::TrackHeader, 0),
                    strip->takeMeterPeak(synth::MeterReader::TrackHeader, 1));
}

juce::StringArray TrackChannelLinkController::switchedOffPlugins(synth::TrackId track) const {
    const auto it = meterStripIds_.find(track.value); // the strip the last getChannelInfo() resolved, see its contract
    return it == meterStripIds_.end() ? juce::StringArray()
                                      : synth::titlesOf(synth::switchedOffPluginsFeeding(graph(), it->second));
}

// ---- (a) Names sync both ways -------------------------------------------------------------

bool TrackChannelLinkController::renameLinkedTrackAndChannel(synth::TrackId track, const juce::String& newName) {
    const auto info = resolve(track);
    if (!info.linked)
        return false;
    const auto* macro = macroForStrip(info.stripUuid);
    if (macro == nullptr)
        return false; // a hand-built, unboxed chain has no channel name to sync - see the header

    const juce::String macroId = macro->id;
    undo_.recordGraphTimelineAndMacroChange(graph(), doc_, macros(), [this, track, macroId, newName] {
        doc_.setTrackName(track, newName);
        if (auto* m = macros().find(macroId))
            m->name = newName;
    });
    graphEditor_.repaint();
    return true;
}

void TrackChannelLinkController::installMacroRenameHook() {
    // Fired from MacroGroupController::renameMacro INSTEAD of its own recordGraphAndMacroChange, so
    // the linked track's name lands in the SAME transaction: one Cmd+Z undoes both halves. Returning
    // false (no linked track) leaves renameMacro to record exactly as it always has.
    graphEditor_.getMacroController().recordMacroRenameHook =
        [this](const juce::String& macroId, const juce::String& newName, const std::function<void()>& renameMutation) {
            const auto track = linkedTrackForMacro(macroId);
            if (!track.isValid())
                return false;
            undo_.recordGraphTimelineAndMacroChange(graph(), doc_, macros(), [this, track, newName, &renameMutation] {
                renameMutation();
                doc_.setTrackName(track, newName);
            });
            return true;
        };
}

// ---- (b) Colour syncs live, both ways -----------------------------------------------------

std::unique_ptr<ColourPickerPopup>
TrackChannelLinkController::buildOwnedMacroColourPicker(synth::TrackId track, juce::PropertiesFile* favourites) {
    const auto* t = doc_.getTrack(track);
    if (t == nullptr)
        return nullptr;
    const auto* macro = macroForTrack(*t);
    if (macro == nullptr)
        return nullptr; // no macro to follow: the header's own picker still works
    if (owningTrackForMacro(macro->id).value != track.value)
        return nullptr; // a macro follows its owning track only; a later track's colour is its own

    const juce::String macroId = macro->id;
    const juce::uint32 originalTrackColour = t->colourArgb;
    const juce::Colour originalMacroColour = macro->colour;

    // Writes BOTH targets with no undo step at all -- the same contract the header's single-target
    // preview already has, just fanned out (docs/layout/colour-overrides.md).
    juce::WeakReference<TrackChannelLinkController> self(this);
    auto applyBoth = [this, self, track, macroId](juce::Colour c) {
        if (self == nullptr)
            return;
        doc_.setTrackColour(track, c.getARGB());
        if (auto* m = macros().find(macroId))
            m->colour = c;
        graphEditor_.getMacroController().refreshCardColours(); // the card paints its colour straight off the MacroSet
    };

    return std::make_unique<ColourPickerPopup>(
        juce::Colour(originalTrackColour), favourites, applyBoth,
        [this, self, track, macroId, originalTrackColour, originalMacroColour, applyBoth](juce::Colour finalColour) {
            if (self == nullptr)
                return;
            if (finalColour.getARGB() == originalTrackColour) {
                // No net change: put both back exactly as they were (a preview may have nudged
                // them) and record nothing -- every other no-op close in this app does the same.
                applyBoth(juce::Colour(originalTrackColour));
                if (auto* m = macros().find(macroId))
                    m->colour = originalMacroColour;
                graphEditor_.getMacroController().refreshCardColours();
                return;
            }
            // ONE undo step whose undo restores BOTH originals: silently put them back first
            // (outside the recorded mutation, so that restore is not itself undoable), then perform
            // the real edit as the one recorded compound step.
            doc_.setTrackColour(track, originalTrackColour);
            if (auto* m = macros().find(macroId))
                m->colour = originalMacroColour;
            undo_.recordGraphTimelineAndMacroChange(graph(), doc_, macros(), [&] {
                doc_.setTrackColour(track, finalColour.getARGB());
                if (auto* m = macros().find(macroId))
                    m->colour = finalColour;
            });
            graphEditor_.getMacroController().refreshCardColours();
        });
}

std::optional<juce::Colour> TrackChannelLinkController::ownedMacroColour(synth::TrackId track) const {
    const auto* t = doc_.getTrack(track);
    const auto* macro = t != nullptr ? macroForTrack(*t) : nullptr;
    if (macro == nullptr || owningTrackForMacro(macro->id).value != track.value)
        return std::nullopt;
    return macro->colour;
}

void TrackChannelLinkController::setOwnedMacroColour(synth::TrackId track, juce::Colour colour) {
    const auto* t = doc_.getTrack(track);
    const auto* macro = t != nullptr ? macroForTrack(*t) : nullptr;
    if (macro == nullptr || owningTrackForMacro(macro->id).value != track.value)
        return;
    if (auto* m = macros().find(macro->id))
        m->colour = colour;
    graphEditor_.getMacroController().refreshCardColours();
}

bool TrackChannelLinkController::recordColourEdit(const std::function<void()>& mutation) {
    undo_.recordGraphTimelineAndMacroChange(graph(), doc_, macros(), mutation);
    graphEditor_.getMacroController().refreshCardColours();
    return true;
}

void TrackChannelLinkController::installMacroColourHooks() {
    // The macro card's picker, mirrored onto the owning track. The mirror (resolved once when the picker opens)
    // writes the track with no undo step on every drag frame, and puts the original back on a close with no net
    // change; the record hook runs the commit as
    // ONE graph+timeline+macro step so a single Cmd+Z restores both. Both decline for a macro no track plays.
    auto& controller = graphEditor_.getMacroController();
    controller.makeMacroColourMirror = [this](const juce::String& macroId) -> std::function<void(juce::Colour)> {
        const auto track = owningTrackForMacro(macroId); // once per picker, not once per drag frame
        if (!track.isValid())
            return {};
        return [this, track](juce::Colour colour) { doc_.setTrackColour(track, colour.getARGB()); };
    };
    controller.recordMacroColourHook = [this](const juce::String& macroId, juce::Colour colour,
                                              const std::function<void()>& recolourMutation) {
        const auto track = owningTrackForMacro(macroId);
        if (!track.isValid())
            return false;
        undo_.recordGraphTimelineAndMacroChange(graph(), doc_, macros(), [this, track, colour, &recolourMutation] {
            recolourMutation();
            doc_.setTrackColour(track, colour.getARGB());
        });
        return true;
    };
}

// Inside one channel-link batch, so every track's resolve() answers from one link map: a fresh graph walk per track
// made each sync -- run on every edit -- O(tracks x cables log cables). Only macro colours are written here, never the
// graph, so the batch's snapshot stays true throughout.
void TrackChannelLinkController::syncMacroColoursToTracks() {
    juce::StringArray seen;
    bool changed = false;
    int index = 0;
    const ChannelLinkBatch batch(this);
    for (const auto& track : doc_.getTracks()) {
        const int trackIndex = index++;
        const auto* macro = macroForTrack(track);
        if (macro == nullptr || seen.contains(macro->id))
            continue; // unowned, or already settled by the first track that plays it
        seen.add(macro->id);
        const auto wanted = synth::ui::resolveTrackColour(track.colourArgb, trackIndex, /*muted=*/false);
        if (macro->colour == wanted)
            continue;
        if (auto* m = macros().find(macro->id)) {
            m->colour = wanted;
            changed = true;
        }
    }
    if (changed)
        graphEditor_.getMacroController().refreshCardColours();
}

// ---- (c) The track header's M/S drive the strip --------------------------------------------

bool TrackChannelLinkController::toggleLinkedChannelMuted(synth::TrackId track) {
    const auto info = resolve(track);
    auto* strip = info.linked ? stripFor(info) : nullptr;
    if (strip == nullptr || !strip->hasMuteParameter())
        return false;

    // The strip's mute is a real AudioParameterBool, so it is part of the graph's JSON and the
    // snapshot pair below is a complete undo step for it.
    undo_.captureBeforeState(graph());
    strip->setMuted(!strip->isMuted());
    undo_.pushSnapshotFromCapture(graph());
    if (linkedStateHook_)
        linkedStateHook_(); // every surface that draws the track muted, not only the clicked header
    return true;
}

bool TrackChannelLinkController::toggleLinkedChannelSoloed(synth::TrackId track) {
    const auto info = resolve(track);
    auto* strip = info.linked ? stripFor(info) : nullptr;
    if (strip == nullptr)
        return false;

    // NEVER ChannelStripModule::setSoloed() directly (Source/CLAUDE.md): the engine owns the
    // soloed-strip count the render-time gate reads. The flag lives in the strip's trusted extra
    // state, so it round-trips through the snapshot; the count is re-derived after an undo by the
    // restore hook's publishTimeline(), which recounts the whole graph.
    undo_.captureBeforeState(graph());
    engine_.setChannelStripSoloed(info.stripId, !strip->isSoloed());
    undo_.pushSnapshotFromCapture(graph());
    if (linkedStateHook_)
        linkedStateHook_(); // a solo dims every other track
    return true;
}

std::optional<bool> TrackChannelLinkController::linkedChannelMuted(synth::TrackId track) const {
    const auto info = resolve(track);
    const auto* strip = info.linked ? stripFor(info) : nullptr;
    if (strip == nullptr || !strip->hasMuteParameter())
        return std::nullopt;
    return strip->isMuted();
}

std::optional<bool> TrackChannelLinkController::linkedChannelSoloed(synth::TrackId track) const {
    const auto info = resolve(track);
    const auto* strip = info.linked ? stripFor(info) : nullptr;
    if (strip == nullptr)
        return std::nullopt;
    return strip->isSoloed();
}

void TrackChannelLinkController::reconcileLinkedTracks() {
    if (reconciling_)
        return;
    const juce::ScopedValueSetter<bool> guard(reconciling_, true);

    syncMacroColoursToTracks();

    // Collected first: the transfer writes the doc, and a doc write notifies listeners while this
    // loop would otherwise still be walking the track list it is mutating through.
    std::vector<synth::TrackId> muted, soloed;
    for (const auto& track : doc_.getTracks()) {
        if (!track.muted && !track.soloed)
            continue;
        const auto info = resolve(track.id);
        meterStripIds_[track.id.value] = info.stripId;
        if (!info.linked || stripFor(info) == nullptr)
            continue;
        if (track.muted)
            muted.push_back(track.id);
        if (track.soloed)
            soloed.push_back(track.id);
    }

    for (const auto id : muted) {
        const auto info = resolve(id);
        if (auto* strip = stripFor(info); strip != nullptr && strip->hasMuteParameter())
            strip->setMuted(true);
        doc_.setTrackMuted(id, false);
    }
    for (const auto id : soloed) {
        const auto info = resolve(id);
        engine_.setChannelStripSoloed(info.stripId, true);
        doc_.setTrackSoloed(id, false);
    }
}

// ---- The channel chip's click ---------------------------------------------------------------

void TrackChannelLinkController::revealChannelForTrack(synth::TrackId track) {
    const auto info = resolve(track);
    if (!info.hasChannel)
        return;

    // The mixer panel's own reveal, when it exists and can show the strip's column
    // -- open/focus the dock on the Mixer tab and flash/select the column, per the ticket. Falls
    // through to the canvas reveal below when unset or unsuccessful (docs/mixer/panel.md's "mixer hidden by
    // preference" case -- no such preference exists yet, so today this only differs before the
    // hook is installed).
    if (mixerRevealHook_ && mixerRevealHook_(info.stripId))
        return;

    if (canvasRevealHook_)
        canvasRevealHook_();
    // Scroll into view AND select -- the Locate Master contract (a chip's whole point is finding
    // something that may be off-screen), not the binding chip's highlight-only one.
    const auto* macro = macroForStrip(info.stripUuid);
    if (macro != nullptr) {
        const bool collapsed = macro->collapsed;
        const auto cardCentre = macro->bounds.toFloat().getCentre();
        graphEditor_.getMacroController().selectMacro(macro->id, /*additive=*/false);
        if (collapsed) {
            graphEditor_.flyViewTo(cardCentre);
            return;
        }
    } else {
        graphEditor_.selectModule(info.stripId, /*additive=*/false);
    }

    for (auto* comp : graphEditor_.getModuleComponents()) {
        if (comp != nullptr && comp->getNodeId() == info.stripId) {
            graphEditor_.flyViewTo(comp->getBounds().toFloat().getCentre());
            return;
        }
    }
}

} // namespace synth::ui
