// Concern: Render to audio track -- which tracks render, the chunked offline render behind a progress window, moving
// the rendered files into the project like takes, and the one undo step that adds the audio tracks and mutes what they
// replace. See docs/timeline/render-to-audio.md.

#include "MainComponentRenderToAudio.h"
#include "MainComponentRenderToAudioPlan.h"

#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentAudioImport.h"
#include "Mixer/ChannelMacroLookup.h"
#include "Mixer/FreezeChain.h"
#include "Mixer/TrackChannelLink.h"
#include "Modules/TimelineAudioSourceModule.h"
#include "Timeline/PeaksFile.h"
#include "Timeline/RenderEdgeDeclick.h"
#include "Timeline/TakeCaptureWriter.h"
#include "Timeline/TrackFolders.h"
#include "Transport/RenderPreRoll.h"
#include "Transport/StemRunner.h"
#include "UI/Chrome/RenderProgressDialog.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/PopupMotion.h"
#include <algorithm>
#include <memory>

namespace {

using AudioTake = synth::maincomponent::AudioTake;

bool progressDialogEnabled = true;

// Rendered past the range's end so a reverb or delay tail is in the file; the clip still ends at the range.
constexpr double kTailSeconds = 2.0;
constexpr int kRenderBlockSize = 512;
constexpr int kRenderChunkBlocks = 64;
constexpr int kRenderTickMs = 10;

} // namespace

namespace {

using Item = MainComponentRenderToAudio::Item;
using Plan = MainComponentRenderToAudio::Plan;

bool isRenderableKind(synth::TrackKind kind) {
    return kind == synth::TrackKind::Midi || kind == synth::TrackKind::Audio;
}

} // namespace

std::vector<Item> MainComponentRenderToAudio::resolveItems(MainComponent& mc,
                                                           const std::vector<synth::ui::RenderSpan>& spans,
                                                           bool allowChannelless) {
    std::vector<Item> items;
    const synth::TrackChannelLinkMap links(mc.audioEngine.getGraph());
    for (const auto& span : spans) {
        const auto* track = mc.timelineDoc.getTrack(span.track);
        if (track == nullptr || !isRenderableKind(track->kind) || !(span.endBeat > span.startBeat))
            continue;
        const auto link = links.resolve(mc.timelineDoc, span.track);
        auto stripOrSource = link.stripId;
        if (!link.hasChannel) {
            // A flatten of an audio track no strip carries is taken from its own "Track Audio" node instead.
            const auto* node = allowChannelless && track->kind == synth::TrackKind::Audio
                                   ? links.nodeByUuid(track->bindingUuid)
                                   : nullptr;
            if (node == nullptr || dynamic_cast<TimelineAudioSourceModule*>(node->getProcessor()) == nullptr)
                continue;
            stripOrSource = node->nodeID;
        }
        Item item;
        item.source = span.track;
        item.sourceName = track->name;
        item.colour = track->colourArgb;
        item.startBeat = span.startBeat;
        item.endBeat = span.endBeat;
        item.strip = stripOrSource;
        item.channelless = !link.hasChannel;
        item.dropTrack = span.dropTrack;
        item.dropStartBeat = span.dropStartBeat;
        item.hold = span.hold;
        items.push_back(std::move(item));
    }
    return items;
}

namespace {

void deleteRenderedFiles(const std::vector<AudioTake>& takes) {
    for (const auto& take : takes) {
        take.wavFile.deleteFile();
        take.peaksFile.deleteFile();
    }
}

} // namespace

// Moves each strip's rendered file into the project as `render-N` and writes its peaks, so the waveform draws at once.
// On any failure the files already placed are deleted and false comes back.
bool MainComponentRenderToAudio::placeRenderedFiles(MainComponent& mc, Plan& plan, const synth::StemResult& result) {
    std::vector<AudioTake> placed;
    for (auto& item : plan.items) {
        const auto found = std::find(result.stemStrips.begin(), result.stemStrips.end(), item.strip);
        if (found == result.stemStrips.end()) {
            deleteRenderedFiles(placed);
            return false;
        }
        const auto rendered = result.stemFiles[(int)(found - result.stemStrips.begin())];
        const auto owner = std::find_if(plan.items.begin(), plan.items.end(),
                                        [&item](const Item& other) { return other.strip == item.strip; });
        if (&*owner != &item) {
            item.file = owner->file; // another track on this strip already placed the file
            continue;
        }
        AudioTake take;
        if (!mc.chooseTakeFiles(take, placed,
                                plan.onFlattened ? "sound"
                                : plan.freeze    ? "freeze"
                                                 : "render") ||
            !rendered.moveFileTo(take.wavFile)) {
            deleteRenderedFiles(placed);
            return false;
        }
        placed.push_back(take);
        if (!synth::PeaksFile::writeForAudioFile(take.wavFile, take.peaksFile,
                                                 synth::TakeCaptureWriter::kPeakBucketSize)) {
            deleteRenderedFiles(placed);
            return false;
        }
        item.file = take;
    }
    return true;
}

// The edit itself, inside one recorded change: for each source a new Audio track right under it holding the render,
// and the source's clips split at the span's edges with the ones inside muted.
int MainComponentRenderToAudio::addRenderedTracks(MainComponent& mc, const Plan& plan) {
    auto& doc = mc.timelineDoc;
    int added = 0;
    for (const auto& item : plan.items) {
        // A drop's track can go or freeze while the render runs; the source is then left as it was.
        if (item.dropTrack && !canTakeDrop(doc, *item.dropTrack))
            continue;
        // A channel several covered tracks share is rendered once, as the sum it is: the first of them gets the track.
        if (item.fileOwner && addRenderedTrack(mc, item))
            ++added;
        for (const auto inside : doc.splitClipsAtRangeEdges({item.source}, item.startBeat, item.endBeat,
                                                            {plan.secondsPerBeat, &plan.tempo}))
            doc.setClipMuted(inside, true);
    }
    mc.graphEditor.updateComponents();
    return added;
}

bool MainComponentRenderToAudio::canTakeDrop(const synth::TimelineDoc& doc, synth::TrackId track) {
    const auto* target = doc.getTrack(track);
    return target != nullptr && target->kind == synth::TrackKind::Audio && !target->freeze.active();
}

// The render as one clip on `track`, `item`'s span long.
bool MainComponentRenderToAudio::addRenderedClip(synth::TimelineDoc& doc, const Item& item, synth::TrackId track,
                                                 double startBeat) {
    const auto clip = doc.addClip(track, startBeat, item.endBeat - item.startBeat, item.sourceName);
    if (clip.isValid()) {
        doc.setClipAsset(clip, item.file.assetRef, item.offsetSeconds);
        doc.setClipFades(clip, item.fadeInBeats, item.fadeOutBeats);
    }
    return clip.isValid();
}

// One new Audio track with its channel, named and coloured after `item`'s source, placed right under it and holding the
// render as one clip at the item's span.
bool MainComponentRenderToAudio::addRenderedTrack(MainComponent& mc, const Item& item) {
    auto& doc = mc.timelineDoc;
    if (item.dropTrack)
        return addRenderedClip(doc, item, *item.dropTrack, item.dropStartBeat);
    juce::String ignoredName;
    const auto id = MainComponentAudioImport::buildAudioTrackChannel(mc, (int)doc.getTracks().size(), ignoredName);
    if (!id.isValid())
        return false;
    const juce::String name = item.trackName.isNotEmpty() ? item.trackName : item.sourceName + " audio";
    doc.setTrackName(id, name);
    doc.setTrackColour(id, item.colour);
    // The channel is named after its macro, which the mixer shows.
    if (const auto* track = doc.getTrack(id))
        if (const auto* channel =
                synth::nearestChannelMacro(mc.audioEngine.getGraph(), mc.graphEditor.getMacros(), track->bindingUuid))
            if (auto* macro = mc.graphEditor.getMacros().find(channel->id))
                macro->name = name;

    const auto& tracks = doc.getTracks();
    const auto source =
        std::find_if(tracks.begin(), tracks.end(), [&item](const synth::Track& t) { return t.id == item.source; });
    if (source != tracks.end())
        doc.moveTrack(id, (int)(source - tracks.begin()) + 1);

    addRenderedClip(doc, item, id, item.startBeat);
    return true;
}

// Queued from the render's completion rather than run inline: the edit rebuilds the clip lanes, and the completion
// still has the finished runner on the stack.
void MainComponentRenderToAudio::commitRender(Safe safe, std::shared_ptr<Plan> plan) {
    auto* mc = safe.getComponent();
    if (mc == nullptr)
        return;
    int added = 0;
    const bool pushed = [&] {
        const MainComponent::TrackGrowInScope growIn(*mc);
        return mc->undoManager.recordGraphTimelineAndMacroChange(mc->audioEngine.getGraph(), mc->timelineDoc,
                                                                 mc->graphEditor.getMacros(),
                                                                 [&] { added = addRenderedTracks(*mc, *plan); });
    }();
    mc->isBounceInProgress_ = false;
    mc->reconcileTimelineAfterGraphChange();
    if (!pushed || added == 0) {
        std::vector<AudioTake> files;
        for (const auto& item : plan->items)
            if (item.fileOwner)
                files.push_back(item.file);
        deleteRenderedFiles(files);
        mc->statusBar.showMessage("Could not add the rendered audio");
        return;
    }
    // A drag renders one source onto one track, which the message can name.
    const auto& drop = plan->items.front().dropTrack;
    const auto* target = drop ? mc->timelineDoc.getTrack(*drop) : nullptr;
    mc->statusBar.showMessage(target != nullptr ? "Rendered to " + target->name
                                                : "Rendered " + juce::String(added) +
                                                      (added == 1 ? " track" : " tracks") + " to audio");
}

namespace {

// Whether an audio clip of `source` starts (or ends) exactly at `beat` and none plays across it: playback has already
// ramped that edge, or left it as the file has it.
bool isSourceClipEdge(const synth::TimelineDoc& doc, synth::TrackId source, double beat, bool start) {
    constexpr double kSame = 1.0e-6;
    const auto* track = doc.getTrack(source);
    if (track == nullptr || track->kind != synth::TrackKind::Audio)
        return false;
    bool edge = false;
    for (const auto& clip : track->clips) {
        const double end = clip.startBeat + clip.lengthBeats;
        if (clip.muted)
            continue;
        if (clip.startBeat < beat - kSame && end > beat + kSame)
            return false;
        edge = edge || std::abs((start ? clip.startBeat : end) - beat) <= kSame;
    }
    return edge;
}

// Where a rendered clip cuts a sounding signal it gets a short fade, so a loop wrap or a cut does not click. An edge
// the source already had (nothing beyond it in the file) gets none, and the file is cut there, so the new clip neither
// fades nor ramps a second time.
void measureEdgeFades(Plan& plan, const synth::TimelineDoc& doc) {
    if (!synth::renderEdgeFadesEnabledForTest())
        return;
    for (auto& item : plan.items) {
        const double endSeconds =
            item.offsetSeconds + plan.tempo.secondsFromBeat(item.endBeat) - plan.tempo.secondsFromBeat(item.startBeat);
        const auto& wav = item.file.wavFile;
        const auto fades = synth::measureRenderEdgeFades(wav, plan.tempo, item.startBeat, item.endBeat,
                                                         item.offsetSeconds, endSeconds);
        const double fileEnd =
            plan.tempo.secondsFromBeat(plan.endBeat) - plan.tempo.secondsFromBeat(plan.startBeat) + kTailSeconds + 1.0;
        const bool startKept = isSourceClipEdge(doc, item.source, item.startBeat, true) &&
                               synth::isSilentBetween(wav, 0.0, item.offsetSeconds);
        const bool endKept =
            isSourceClipEdge(doc, item.source, item.endBeat, false) && synth::isSilentBetween(wav, endSeconds, fileEnd);
        item.fadeInBeats = startKept ? 0.0 : fades.fadeInBeats;
        item.fadeOutBeats = endKept ? 0.0 : fades.fadeOutBeats;
        // A file several tracks share keeps its length: their clips read different spans of it.
        const bool shared = std::count_if(plan.items.begin(), plan.items.end(),
                                          [&wav](const auto& other) { return other.file.wavFile == wav; }) > 1;
        const bool cutStart = startKept && item.offsetSeconds > 0.0;
        const bool cutEnd = endKept;
        if (!shared && (cutStart || cutEnd) &&
            synth::trimWav(wav, cutStart ? item.offsetSeconds : 0.0, endKept ? endSeconds : fileEnd)) {
            if (cutStart)
                item.offsetSeconds = 0.0;
            synth::PeaksFile::writeForAudioFile(wav, item.file.peaksFile, synth::TakeCaptureWriter::kPeakBucketSize);
        }
    }
}

} // namespace

// The runner's completion: closes the progress window, then either cleans up (cancel, failure) or places the files and
// queues the commit.
void MainComponentRenderToAudio::finishRender(Safe safe, Window window, std::shared_ptr<Plan> plan,
                                              const synth::StemResult& result) {
    if (window != nullptr)
        synth::ui::PopupMotion::dismissModal(*window);
    auto* mc = safe.getComponent();
    if (mc == nullptr) {
        plan->scratch.deleteRecursively();
        return;
    }
    mc->stemRunner_.reset();
    mc->audioEngine.getTransport().releaseDisplaySnapshot(); // the render has put the transport back by now

    const bool placed = result.ok && placeRenderedFiles(*mc, *plan, result);
    if (placed)
        measureEdgeFades(*plan, mc->timelineDoc);
    plan->scratch.deleteRecursively();
    if (!placed) {
        mc->isBounceInProgress_ = false;
        const bool cancelled = result.message.containsIgnoreCase("cancelled");
        if (plan->onFlattened)
            plan->onFlattened(false, {});
        else
            mc->statusBar.showMessage(cancelled ? "Render cancelled" : "Render failed: " + result.message);
        return;
    }
    if (plan->onFlattened) {
        mc->isBounceInProgress_ = false;
        plan->onFlattened(true, plan->items.front().file);
        return;
    }
    juce::MessageManager::callAsync([safe, plan] {
        if (plan->freeze)
            commitFreeze(safe, plan);
        else
            commitRender(safe, plan);
    });
}

MainComponentRenderToAudio::Window MainComponentRenderToAudio::openProgressWindow(MainComponent& mc,
                                                                                  const juce::String& title) {
    if (!progressDialogEnabled)
        return {};
    Safe safe(&mc);
    auto* dialog = new synth::ui::RenderProgressDialog(
        [safe] { return safe != nullptr && safe->stemRunner_ != nullptr ? safe->stemRunner_->getProgress() : 1.0; });
    if (title == "Freezing track")
        dialog->setStatusText("Freezing track...");
    dialog->onCancel = [safe] {
        if (safe != nullptr && safe->stemRunner_ != nullptr)
            safe->stemRunner_->cancel();
    };
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(dialog);
    options.dialogTitle = title;
    options.componentToCentreAround = &mc;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.escapeKeyTriggersCloseButton = false;
    auto* window = synth::ui::PopupMotion::launchDialog(options);
    if (window != nullptr) {
        window->enterModalState(true, nullptr, true);
        dialog->focusCancelButton();
    }
    return window;
}

namespace {

void fillRange(Plan& plan, const synth::TempoMapData& tempo) {
    plan.startBeat = plan.items.front().startBeat;
    plan.endBeat = plan.items.front().endBeat;
    for (auto& item : plan.items) {
        plan.startBeat = std::min(plan.startBeat, item.startBeat);
        plan.endBeat = std::max(plan.endBeat, item.endBeat);
    }
    // One rate for the whole render (its average across a tempo change); offsets follow the map exactly.
    plan.secondsPerBeat = 60.0 / tempo.averageBpm(plan.startBeat, plan.endBeat);
    plan.tempo = tempo;
    for (auto& item : plan.items)
        item.offsetSeconds = tempo.secondsFromBeat(item.startBeat) - tempo.secondsFromBeat(plan.startBeat);
    for (auto& item : plan.items)
        item.fileOwner = std::none_of(plan.items.begin(), plan.items.end(), [&item](const Item& other) {
            return &other < &item && other.strip == item.strip;
        });
}

} // namespace

std::vector<synth::TrackId> MainComponentRenderToAudio::renderableTracks(MainComponent& mc,
                                                                         const std::vector<synth::TrackId>& tracks) {
    std::vector<synth::ui::RenderSpan> spans;
    for (const auto track : tracks)
        spans.push_back({track, 0.0, 1.0});
    std::vector<synth::TrackId> renderable;
    for (const auto& item : resolveItems(mc, spans))
        renderable.push_back(item.source);
    return renderable;
}

juce::File MainComponentRenderToAudio::makeScratchFolder() {
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory);
    auto& random = juce::Random::getSystemRandom();
    for (int attempt = 0; attempt < 16; ++attempt) {
        const auto name = "agentsynth-render-" + juce::String::toHexString(random.nextInt64());
        const auto folder = temp.getChildFile(name);
        if (!folder.exists() && folder.createDirectory().wasOk())
            return folder;
    }
    return temp.getNonexistentChildFile("agentsynth-render", "", false);
}

bool MainComponentRenderToAudio::request(MainComponent& mc, const std::vector<synth::ui::RenderSpan>& spans,
                                         bool freeze) {
    return startRender(mc, spans, freeze, {});
}

// One start for all three jobs: a render to new tracks, a freeze, or a flatten (`flatten` set), which taps the strip
// input like a freeze, ends with the span (no tail) and shows no progress window.
bool MainComponentRenderToAudio::startRender(MainComponent& mc, const std::vector<synth::ui::RenderSpan>& spans,
                                             bool freeze, FlattenDone flatten) {
    if (mc.isRecordingActive()) {
        mc.statusBar.showMessage("Can't render to audio while recording");
        return false;
    }
    if (mc.isBounceInProgress_) {
        mc.statusBar.showMessage("Can't render to audio while an export or another render is running");
        return false;
    }
    const bool flattening = flatten != nullptr;
    auto plan = std::make_shared<Plan>();
    plan->freeze = freeze;
    plan->onFlattened = std::move(flatten);
    plan->items = resolveItems(mc, spans, flattening);
    if (plan->items.empty()) {
        mc.statusBar.showMessage("Nothing to render: no track in the selection has a mixer channel");
        return false;
    }

    fillRange(*plan, mc.audioEngine.getTransport().getTempoMap());

    synth::BounceOptions options;
    options.startBeat = plan->startBeat;
    options.endBeat = plan->endBeat;
    options.tailSeconds = flattening ? 0.0 : kTailSeconds;
    const double rate = mc.audioEngine.getGraph().getSampleRate();
    options.sampleRate = rate > 0.0 ? rate : 44100.0;
    options.blockSize = kRenderBlockSize;
    options.bitDepth = 24;
    options.numChannels = 2;
    options.format = synth::BounceFormat::Wav;

    synth::StemSessionOptions session;
    session.tapBeforeSolo = true;
    session.tapStripInput =
        freeze || flattening; // a freeze keeps the fader, pan and sends live, so it renders what reaches them
    session.endOnTheRange = flattening;
    for (const auto& item : plan->items) {
        (item.channelless ? session.onlySources : session.onlyStrips).push_back(item.strip);
        if (!freeze && !flattening)
            session.unmuteStrips.push_back(item.strip);
    }

    synth::applyRenderPreRoll(session, mc.audioEngine.getTransport().getDocumentState(), plan->tempo, options);

    plan->scratch = makeScratchFolder();

    // Publishing right before the render, as export does, makes a stale timeline binding impossible.
    mc.publishTimelineAndRebindRecorder();
    mc.isBounceInProgress_ = true;

    // A flatten has no progress window over the app, so the transport readouts are frozen instead.
    if (flattening)
        mc.audioEngine.getTransport().holdDisplaySnapshot();

    Safe safe(&mc);
    auto window = std::make_shared<Window>();
    mc.stemRunner_ = std::make_unique<synth::StemRunner>(
        mc.audioEngine, plan->scratch, options,
        [safe, window, plan](synth::StemResult result) { finishRender(safe, *window, plan, result); },
        kRenderChunkBlocks, kRenderTickMs, nullptr, session);
    if (!flattening)
        *window = openProgressWindow(mc, freeze ? "Freezing track" : "Rendering to audio");
    return true;
}

void MainComponentRenderToAudio::setProgressDialogEnabledForTest(bool enabled) { progressDialogEnabled = enabled; }

bool MainComponentRenderToAudio::isIdleForTest(const MainComponent& mc) { return mc.isExportAvailable(); }

void MainComponentRenderToAudio::cancelForTest(MainComponent& mc) {
    if (mc.stemRunner_ != nullptr)
        mc.stemRunner_->cancel();
}

// Flatten: what a track plays over a span, rendered to one loose file in the project (the source of "Make a sound").
// Nothing in the document changes, so callers decide what the file becomes.
juce::String MainComponentRenderToAudio::flattenProblem(MainComponent& mc, synth::TrackId trackId) {
    const auto& doc = mc.timelineDoc;
    const auto* track = doc.getTrack(trackId);
    if (track == nullptr || track->kind != synth::TrackKind::Audio)
        return "Only an audio track can make a sound";
    if (track->freeze.active())
        return "Unfreeze " + track->name + " to make a sound from it";
    if (track->armed)
        return "Disarm " + track->name + " to make a sound from it";
    if (synth::isMutedWithFolder(doc, *track))
        return "Unmute " + track->name + " to make a sound from it";
    // Solo-gated by the timeline, the chain would render silence into the file.
    const auto& tracks = doc.getTracks();
    const bool anySolo = std::any_of(tracks.begin(), tracks.end(), [&doc](const synth::Track& t) {
        return (t.kind == synth::TrackKind::Midi || t.kind == synth::TrackKind::Audio) &&
               synth::isSoloedWithFolder(doc, t);
    });
    if (anySolo && !synth::isSoloedWithFolder(doc, *track))
        return "Solo " + track->name + " or clear the solo to make a sound from it";
    const bool channelless = !synth::TrackChannelLinkMap(mc.audioEngine.getGraph()).resolve(doc, trackId).hasChannel;
    if (mc.isRecordingActive())
        return "Stop recording to make a sound";
    if (mc.isBounceInProgress_)
        return "Wait for the export or render that is running";
    // Its clips play from the track's own node; the freeze chain only matters when a strip carries the track.
    return channelless ? juce::String() : synth::resolveFreezeChain(mc.audioEngine.getGraph(), doc, trackId).problem;
}

bool MainComponentRenderToAudio::flatten(MainComponent& mc, synth::TrackId track, double startBeat, double endBeat,
                                         FlattenDone done) {
    if (const auto problem = flattenProblem(mc, track); problem.isNotEmpty()) {
        mc.statusBar.showMessage(problem);
        return false;
    }
    synth::ui::RenderSpan span;
    span.track = track;
    span.startBeat = startBeat;
    span.endBeat = endBeat;
    return startRender(mc, {span}, false, std::move(done));
}
