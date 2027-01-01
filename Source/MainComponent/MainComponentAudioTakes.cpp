// Concern: audio takes -- which armed Audio tracks record and from where, starting their captures (the track's own
// input through the engine's input recorder, or the whole mix through the master Rec Tap), the live strips, and
// the one commit that turns every take into a clip, and Make a sound.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentInternal.h"
#include "MainComponentMakeASound.h"
#include "MainComponentRenderToAudio.h"
#include "MainComponentRenderToAudioPlan.h"
#include "MainComponentTypes.h"
#include "MakeASoundSlices.h"
#include "Mixer/TrackChannelLink.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/SamplerModule.h"
#include "ProjectBundle.h"
#include "Timeline/PunchReplace.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TakePlacement.h"
#include "Timeline/UniqueTrackName.h"
#include "Transport/PathLatency.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Timeline/MakeASoundPanel.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UserSettings.h"
#include <algorithm>

namespace {

using AudioTake = synth::maincomponent::AudioTake;
using TakeResult = synth::TakeCaptureWriter::TakeResult;

// Upper bound on the take-number search. A folder with 10000 takes in it is a bug report, not a
// session, and an unbounded loop on a stat() call is not something a UI click should be able to do.
constexpr int kMaxTakeNumber = 10000;

// Points the live tap of the strip `node` at a recording slot's buffer. False when the strip is gone.
bool armStripLiveTap(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node,
                     juce::AudioBuffer<float>* buffer) {
    auto* found = graph.getNodeForId(node);
    auto* strip = found != nullptr ? dynamic_cast<ChannelStripModule*>(found->getProcessor()) : nullptr;
    if (strip == nullptr || buffer == nullptr)
        return false;
    strip->setLiveTapBuffer(buffer);
    return true;
}

// Disarms by scanning every strip rather than remembering one: an undo mid-take may have rebuilt the graph, so the
// strip that was armed can be a different object (or gone) by the time the take ends.
void disarmStripLiveTaps(juce::AudioProcessorGraph& graph, const juce::AudioBuffer<float>* buffer) {
    for (auto* node : graph.getNodes())
        if (node != nullptr)
            if (auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor()))
                if (strip->getLiveTapBuffer() == buffer)
                    strip->setLiveTapBuffer(nullptr);
}

// Stops one take's capture wherever it runs. A tap that vanished (an undo mid-take rebuilt the graph without it)
// has nothing to stop, which loses that take rather than crashing.
TakeResult stopTakeCapture(const AudioTake& take, RecordTapModule* tap, synth::InputTakeRecorder& recorder,
                           juce::AudioProcessorGraph& graph) {
    if (take.source == AudioTake::Source::Track)
        disarmStripLiveTaps(graph, recorder.getStripSlotBuffer(take.inputSlot));
    if (take.source != AudioTake::Source::WholeMix)
        return recorder.stopSlot(take.inputSlot);
    return tap != nullptr ? tap->stopCapture() : TakeResult{};
}

void deleteTakeFiles(const AudioTake& take) {
    take.wavFile.deleteFile();
    take.peaksFile.deleteFile();
}

// Samples -> beats through the tempo, rate and round-trip latency FROZEN at record-on, never the live engine
// values: a device change mid-take forces an early commit, and by then the engine may already run the new rate
// while the take's anchor and WAV are still in the old one. See Source/Timeline/TakePlacement.h.
synth::TakePlacement placeTake(const AudioTake& take, const TakeResult& result) {
    synth::TakePlacementInput input;
    input.takeLengthSamples = result.lengthSamples;
    input.captureStartValid = result.captureStartValid;
    input.captureStartTimelineSample = result.captureStartTimelineSample;
    input.captureStartBlockOffset = result.captureStartBlockOffset;
    input.punchInBeat = std::max(take.punchInBeat, take.punchStartBeat);
    input.punchOutBeat = take.punchOutBeat;
    input.recordingLatencySamples = take.captureRecordingLatencySamples;
    input.sampleRate = take.captureSampleRate > 0.0 ? take.captureSampleRate : 44100.0;
    input.bpm = take.captureBpm > 0.0 ? take.captureBpm : 120.0;
    input.tempoMap = &take.captureTempoMap;
    input.minClipLengthBeats = detail::kMinAudioClipLengthBeats;
    // Captured from the pass before: counted back from the loop start, so the wrap is one unbroken stretch of time.
    if (take.startsBeforeWrap) {
        const auto& map = take.captureTempoMap;
        const double loopSeconds =
            map.secondsFromBeat(take.captureLoopEndBeat) - map.secondsFromBeat(take.captureLoopStartBeat);
        input.captureStartTimelineSample -= (juce::int64)std::llround(loopSeconds * input.sampleRate);
    }
    return synth::computeTakePlacement(input);
}

// Whether the loop was on when the playhead reached the wrap `sourceSeconds` into the file. The audio of that beat was
// captured one round trip after the transport passed it, so the latency comes off first; the one-frame slack is a wrap
// rounded to the first sample of the block that turned the loop off.
bool loopWasOnAt(const AudioTake& take, const TakeResult& result, double sourceSeconds) {
    const double frame = sourceSeconds * take.captureSampleRate - (double)take.captureRecordingLatencySamples;
    const auto& toggles = result.loopToggleFrames;
    const auto before =
        std::count_if(toggles.begin(), toggles.end(), [frame](juce::int64 at) { return (double)at < frame - 1.0; });
    return before % 2 == 0;
}

// Every pass of a recording that rolled over the loop goes on a take lane of its own, down from the picked lane, and
// the track plays the latest; past what a track holds, the oldest passes are left out (their audio stays in the file).
// False for one pass with no lane picked, which commits a plain clip on the track.
bool addPassesAsTakes(synth::TimelineDoc& doc, const AudioTake& take, const TakeResult& result,
                      const synth::TakePlacement& placement) {
    const auto* map = &take.captureTempoMap;
    const double secondsPerBeat = 60.0 / take.captureBpm;
    auto passes = synth::splitIntoPasses(
        placement.clipStartBeat, placement.clipLengthBeats, placement.sourceStartSeconds, take.captureLooping,
        take.captureLoopStartBeat, take.captureLoopEndBeat, secondsPerBeat, detail::kMinAudioClipLengthBeats, map,
        [&](double sourceSeconds) { return loopWasOnAt(take, result, sourceSeconds); });
    if (passes.size() < 2 && take.lane == synth::TakeLaneId{})
        return false;
    const auto lane = doc.settleRow({take.track, take.lane}).lane;
    std::vector<synth::Take> takes;
    for (const auto& pass : passes)
        takes.push_back({take.assetRef, pass.sourceStartSeconds, pass.startBeat, pass.lengthBeats, {}});
    return synth::addTakes(doc, take.track, std::move(takes), {secondsPerBeat, map}, lane);
}

} // namespace

// The live master tap, or nullptr. Resolves `hint` first and falls back to a scan: an undo taken mid-take rebuilds
// the graph and renumbers nodes, and losing the tap that way must lose the take, not crash. The tap is a
// singleton, so the scan still identifies it unambiguously.
RecordTapModule* MainComponent::findMasterRecordTap(juce::AudioProcessorGraph::NodeID hint) const {
    auto& graph = const_cast<MainComponent*>(this)->audioEngine.getGraph();
    if (auto* node = graph.getNodeForId(hint))
        if (auto* tap = dynamic_cast<RecordTapModule*>(node->getProcessor()))
            return tap;
    for (auto* node : graph.getNodes())
        if (node != nullptr)
            if (auto* tap = dynamic_cast<RecordTapModule*>(node->getProcessor()))
                return tap;
    return nullptr;
}

// Where this take's files go: `<bundle>/Audio/<stem>-N.wav` + `<bundle>/Peaks/<stem>-N.agpk` for a saved project,
// `<app data>/Recordings/<stem>-N.wav` + `.agpk` for one never saved (see the unsaved-project policy on
// ProjectBundle). `stem` is "take" for a recording and "render" for a render to audio. N is the first number free on
// disk and not already given to a take in `reserved` (the other takes of the same Record press, whose files may not
// exist yet). Fills the file/assetRef fields of `take`; false if the directories could not be created or no number
// is free.
bool MainComponent::chooseTakeFiles(AudioTake& take, const std::vector<AudioTake>& reserved,
                                    const juce::String& stem) const {
    juce::File audioDir;
    juce::File peaksDir;
    juce::String refPrefix;

    if (currentBundleDir_ != juce::File() && synth::ProjectBundle::isBundle(currentBundleDir_)) {
        audioDir = currentBundleDir_.getChildFile(synth::ProjectBundle::kAudioSubdirName);
        peaksDir = currentBundleDir_.getChildFile(synth::ProjectBundle::kPeaksSubdirName);
        refPrefix = juce::String(synth::ProjectBundle::kAudioSubdirName) + "/";
    } else {
        // An UNSAVED project has no bundle, so takes land in app data and the clip's assetRef carries the reserved
        // "Recordings/" prefix; saveToFile() moves them into the bundle on the first save
        // (synth::AssetManager::adoptRecordingsAssets) and rewrites the refs, so project.json never carries one.
        auto root = synth::userSettingsRootDirectory().getChildFile(detail::kRecordingsFolderName);
        audioDir = root;
        peaksDir = root;
        refPrefix = juce::String(detail::kRecordingsFolderName) + "/";
    }

    if (!audioDir.exists() && !audioDir.createDirectory().wasOk())
        return false;
    if (!peaksDir.exists() && !peaksDir.createDirectory().wasOk())
        return false;

    // Both files are checked so a take never half-overwrites an earlier one.
    for (int n = 1; n <= kMaxTakeNumber; ++n) {
        const juce::String name = stem + "-" + juce::String(n);
        const auto wav = audioDir.getChildFile(name + ".wav");
        const auto peaks = peaksDir.getChildFile(name + ".agpk");
        const bool taken = std::any_of(reserved.begin(), reserved.end(),
                                       [&wav](const AudioTake& other) { return other.wavFile == wav; });
        if (taken || wav.exists() || peaks.exists())
            continue;
        take.wavFile = wav;
        take.peaksFile = peaks;
        take.assetRef = refPrefix + name + ".wav";
        return true;
    }
    return false;
}

// Decides, before the transport moves, which armed Audio tracks record and from where: a Device input that is
// connected records it; Whole mix records the master tap (at most one track per press, since the tap is one
// take); Another track records that track's mixer channel (a source whose track was removed or has no channel is
// skipped, and one channel feeds at most one take per press); No input, or an input that is not connected, records
// nothing and says so in `notice`. False -- with the
// record button already reset and the reason on the status bar -- refuses the whole press, exactly like a single
// take used to: no Audio Output to tap, or a take file that cannot be created.
bool MainComponent::resolveAudioTakes(std::vector<AudioTake>& takes, juce::String& notice) {
    const auto refuse = [this](const juce::String& message) {
        timelinePanel.getTransportBar().setRecordingState(false);
        statusBar.showMessage(message);
        return false;
    };
    const auto inputInfo = audioEngine.getAudioInputInfo();
    juce::StringArray problems;
    bool wholeMixTaken = false;
    std::vector<juce::AudioProcessorGraph::NodeID> stripsTaken;

    for (const auto& track : timelineDoc.getTracks()) {
        if (!track.armed || track.kind != synth::TrackKind::Audio)
            continue;
        AudioTake take;
        take.track = track.id;
        take.lane = timelinePanel.recordLaneFor(track.id);
        const auto& input = track.audioInput;
        if (input.kind == synth::AudioInputChoice::Kind::None) {
            problems.add(track.name + " has no input - pick one in the side pane");
            continue;
        }
        if (input.kind == synth::AudioInputChoice::Kind::WholeMix) {
            if (wholeMixTaken) {
                problems.add(track.name + ": the whole mix is already recording on another track");
                continue;
            }
            auto* tapNode = ensureMasterRecordTap();
            if (tapNode == nullptr || dynamic_cast<RecordTapModule*>(tapNode->getProcessor()) == nullptr)
                return refuse("Can't record audio: no Audio Output in the patch");
            take.source = AudioTake::Source::WholeMix;
            take.tapNode = tapNode->nodeID;
            take.numChannels = RecordTapModule::kNumChannels;
            wholeMixTaken = true;
        } else if (input.kind == synth::AudioInputChoice::Kind::Track) {
            const auto* source = timelineDoc.getTrack(input.sourceTrack);
            if (source == nullptr) {
                problems.add(track.name + ": its source track was removed");
                continue;
            }
            const auto link = synth::resolveTrackChannelLink(audioEngine.getGraph(), timelineDoc, input.sourceTrack);
            if (!link.hasChannel) {
                problems.add(track.name + ": its source track has no mixer channel");
                continue;
            }
            if (std::find(stripsTaken.begin(), stripsTaken.end(), link.stripId) != stripsTaken.end()) {
                problems.add(track.name + ": that channel is already recording on another track");
                continue;
            }
            stripsTaken.push_back(link.stripId);
            take.source = AudioTake::Source::Track;
            take.stripNode = link.stripId;
            take.numChannels = 2;
        } else {
            const auto resolved = synth::resolveAudioInput(input, inputInfo);
            if (!resolved.connected) {
                problems.add(track.name + ": its input is not connected");
                continue;
            }
            take.source = AudioTake::Source::Input;
            take.firstChannel = resolved.firstChannel;
            take.numChannels = resolved.numChannels;
        }
        if (!chooseTakeFiles(take, takes))
            return refuse("Can't record audio: could not create the take file");
        takes.push_back(take);
    }
    notice = problems.joinIntoString("; ");
    return true;
}

// Starts every resolved take at record-on, after the locate/play the caller posted (a frame captured before a
// locate would belong to the OLD position). The count-in's pre-roll is therefore recorded and trimmed out at
// commit, from each capture's own sample-accurate anchor. If any capture fails to start, the ones already
// started are stopped and every file of this press is deleted, and the press is refused.
bool MainComponent::startAudioTakes(std::vector<AudioTake>& takes, double punchInBeat, double sampleRate, double bpm) {
    auto& recorder = audioEngine.getInputRecorder();
    auto& graph = audioEngine.getGraph();
    const double rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    for (std::size_t i = 0; i < takes.size(); ++i) {
        auto& take = takes[i];
        bool started = false;
        if (take.source == AudioTake::Source::Input) {
            take.inputSlot =
                recorder.startSlot(take.firstChannel, take.numChannels, take.wavFile, take.peaksFile, rate);
            started = take.inputSlot >= 0;
        } else if (take.source == AudioTake::Source::Track) {
            take.inputSlot = recorder.startStripSlot(take.wavFile, take.peaksFile, rate);
            started = take.inputSlot >= 0;
            if (started && !armStripLiveTap(graph, take.stripNode, recorder.getStripSlotBuffer(take.inputSlot))) {
                recorder.stopSlot(take.inputSlot);
                started = false;
            }
        } else if (auto* tap = findMasterRecordTap(take.tapNode)) {
            started = tap->startCapture(take.wavFile, take.peaksFile, rate, RecordTapModule::kNumChannels);
        }
        if (!started) {
            for (std::size_t j = 0; j < i; ++j)
                stopTakeCapture(takes[j], findMasterRecordTap(takes[j].tapNode), recorder, graph);
            for (const auto& each : takes)
                deleteTakeFiles(each);
            timelinePanel.getTransportBar().setRecordingState(false);
            audioEngine.getMetronome().setForcedOn(false);
            statusBar.showMessage("Can't record audio: the take file could not be opened");
            return false;
        }
        take.punchInBeat = punchInBeat;
        // Frozen NOW, not re-read at commit time -- see the AudioTake field comments.
        take.captureSampleRate = rate;
        take.captureBpm = bpm > 0.0 ? bpm : 120.0;
        take.captureTempoMap = audioEngine.getTransport().getTempoMap();
        const auto position = audioEngine.getTransport().getPositionSnapshot();
        take.captureLooping = !take.onePass && position.looping && position.loopEndPpq > position.loopStartPpq;
        take.captureLoopStartBeat = position.loopStartPpq;
        take.captureLoopEndBeat = position.loopEndPpq;
        // An internal source has no round trip through the device; its strip sounds late by its own effects' delay.
        take.captureRecordingLatencySamples = take.source == AudioTake::Source::Track
                                                  ? synth::PathLatency(graph).at(take.stripNode)
                                                  : audioEngine.getRecordingLatencySamples();
    }
    audioTakes_ = takes;
    return true;
}

// Counterpart to commitMidiRecording(): the ONE place audio takes commit. Stops every capture, places each take,
// then adds every clip in a single recordTimelineChange -- one undo step for the whole press. A no-op unless a
// take is in flight, so both callers (the Record-off click and the poll's commit-on-stop) call it unconditionally.
void MainComponent::commitAudioRecording() {
    if (audioTakes_.empty())
        return;

    // Cleared FIRST: every path out of here means the takes are over, and leaving the list set would let the
    // 10 Hz poll re-enter this on the next tick.
    const std::vector<AudioTake> takes = std::move(audioTakes_);
    audioTakes_.clear();

    struct Placed {
        const AudioTake* take;
        TakeResult result;
        synth::TakePlacement placement;
    };
    std::vector<Placed> placed;
    bool overran = false;
    bool writeFailed = false;
    for (const auto& take : takes) {
        auto result = stopTakeCapture(take, findMasterRecordTap(take.tapNode), audioEngine.getInputRecorder(),
                                      audioEngine.getGraph());
        result.lengthSamples = std::max((juce::int64)0, result.lengthSamples - take.samplesAfterJump);
        overran = overran || result.overran;
        writeFailed = writeFailed || result.writeFailed;
        // Nothing captured (record disengaged during the count-in, or the capture never armed), or everything sits
        // before the punch: the file stays, no clip -- MidiRecorder's "an empty take commits nothing" rule.
        // Recording by playing captures the lead-in unasked, so a take that never reached the range leaves no file.
        const auto placement = result.ok && result.lengthSamples > 0 ? placeTake(take, result) : synth::TakePlacement{};
        if (placement.hasContent)
            placed.push_back({&take, result, placement});
        else if (take.onePass)
            deleteTakeFiles(take);
    }

    timelinePanel.getTransportBar().setRecordingState(false);
    // Every stop ends any in-flight count-in pre-roll, exactly like commitMidiRecording's own call.
    audioEngine.getMetronome().setForcedOn(false);

    if (!placed.empty()) {
        undoManager.recordTimelineChange(timelineDoc, [&] {
            for (const auto& entry : placed) {
                // A punched take replaces what its clip covers: the range is cleared first, in this same undo step.
                if (entry.take->punching())
                    synth::clearRangeForPunch(timelineDoc, entry.take->track, entry.placement.clipStartBeat,
                                              entry.placement.clipStartBeat + entry.placement.clipLengthBeats,
                                              {60.0 / entry.take->captureBpm, &entry.take->captureTempoMap});
                if (addPassesAsTakes(timelineDoc, *entry.take, entry.result, entry.placement))
                    continue;
                const auto clip = timelineDoc.addClip(entry.take->track, entry.placement.clipStartBeat,
                                                      entry.placement.clipLengthBeats, "Take");
                if (!clip.isValid())
                    continue; // the track went away, or it is at kMaxClipsPerTrack
                // The pre-roll (and the latency shift's overhang at timeline 0) is excluded by the WINDOW, not by
                // rewriting the WAV: the file keeps every frame that was captured.
                timelineDoc.setClipAsset(clip, entry.take->assetRef, entry.placement.sourceStartSeconds);
            }
        });
    }

    if (writeFailed)
        statusBar.showMessage("Recording cut short: the disk is full or cannot be written");
    else if (overran)
        statusBar.showMessage("Dropped audio during recording");
}

// One growing strip per rolling take, on the poll. A whole-mix take reads the tap's peaks, an input or track take its
// recorder slot's; neither source is held past the call.
void MainComponent::updateLiveRecordingStrips(double currentBeat) {
    std::vector<synth::ui::TimelineClipLaneArea::LiveRecordingInfo> strips;
    auto& recorder = audioEngine.getInputRecorder();
    for (const auto& take : audioTakes_) {
        synth::ui::TimelineClipLaneArea::LiveRecordingInfo info;
        info.active = true;
        info.track = take.track;
        info.lane = take.lane;
        info.punchBeat = std::max(take.punchInBeat, take.punchStartBeat);
        info.currentBeat = std::min(currentBeat, take.punchOutBeat); // a punched strip stops growing at its range's end
        info.numChannels = take.numChannels;
        if (take.source != AudioTake::Source::WholeMix) {
            const int slot = take.inputSlot;
            info.copyPeaks = [&recorder, slot](std::vector<std::pair<float, float>>& out, std::vector<float>& rms) {
                recorder.copyLivePeaks(slot, out, &rms);
            };
        } else {
            info.tap = findMasterRecordTap(take.tapNode);
            if (info.tap == nullptr)
                continue;
        }
        strips.push_back(std::move(info));
    }
    timelinePanel.getClipLaneArea().updateLiveRecordings(strips);
}

// ---- Make a sound (docs/timeline/take-comping.md#make-a-sound): which beats get flattened, the panel's life and the
// one undo step behind each Create. The Sampler setup is MakeASoundSampler's; the panel is UI/Timeline/MakeASoundPanel.
// ----

namespace {

using synth::makeasound::Kind;
using Span = MainComponentMakeASound::Span;

// The three notes Listen plays: C3, E3 and G3.
const std::vector<int> kListenNotes{60, 64, 67};

// The flattened file while the panel is open. It is deleted with the last holder unless a track took it.
struct Session {
    Session() = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() {
        if (!kept) {
            file.wavFile.deleteFile();
            file.peaksFile.deleteFile();
        }
    }
    Span span;
    juce::Component::SafePointer<juce::Component> returnFocus; // none: the source track's header
    bool created = false;
    juce::String sourceName;
    synth::maincomponent::AudioTake file;
    bool kept = false;
    bool listened = false;
    int listenCount = 0;
};

struct State {
    synth::ui::PopoverSlot slot;
    std::shared_ptr<Session> session;
};

State& stateOf(MainComponent& mc, std::shared_ptr<void>& holder) {
    juce::ignoreUnused(mc);
    if (holder == nullptr)
        holder = std::make_shared<State>();
    return *static_cast<State*>(holder.get());
}

} // namespace

namespace {

// A clip that makes a sound on its own: not muted, and audio.
bool isPlayable(const synth::Clip& clip) { return !clip.muted && clip.assetRef.isNotEmpty(); }

// The stretch of `track`'s playable clips that `wanted` accepts, or none.
template <typename Wanted>
std::optional<Span> spanOfClips(const synth::Track& track, Span::Source source, Wanted&& wanted) {
    std::optional<Span> span;
    for (const auto& clip : track.clips) {
        if (!isPlayable(clip) || !wanted(clip))
            continue;
        const double end = clip.startBeat + clip.lengthBeats;
        if (!span)
            span = Span{track.id, clip.startBeat, end, source};
        span->startBeat = std::min(span->startBeat, clip.startBeat);
        span->endBeat = std::max(span->endBeat, end);
    }
    return span;
}

} // namespace

std::optional<Span> MainComponentMakeASound::spanOfTrack(MainComponent& mc, synth::TrackId trackId) {
    const auto* track = mc.timelineDoc.getTrack(trackId);
    if (track == nullptr || track->kind != synth::TrackKind::Audio)
        return std::nullopt;
    // A comped track means its comp; other clips beside it are left out.
    const auto comp = spanOfClips(*track, Span::Source::Comp,
                                  [track](const synth::Clip& clip) { return synth::comesFromTakeLane(*track, clip); });
    if (comp)
        return comp;
    return spanOfClips(*track, Span::Source::Track, [](const synth::Clip&) { return true; });
}

std::optional<Span> MainComponentMakeASound::spanOfClip(MainComponent& mc, synth::ClipId clipId) {
    const auto* clip = mc.timelineDoc.getClip(clipId);
    const auto* track = clip != nullptr ? mc.timelineDoc.getTrackForClip(clipId) : nullptr;
    if (track == nullptr || track->kind != synth::TrackKind::Audio || clip->assetRef.isEmpty() ||
        mc.timelineDoc.getRowForClip(clipId).isLane()) // a sound is made from what the track plays
        return std::nullopt;
    if (synth::comesFromTakeLane(*track, *clip))
        return spanOfClips(*track, Span::Source::Comp,
                           [track](const synth::Clip& each) { return synth::comesFromTakeLane(*track, each); });
    return Span{track->id, clip->startBeat, clip->startBeat + clip->lengthBeats, Span::Source::Clip};
}

namespace {

// The panel's one line on what Create makes.
juce::String whatCreateMakes(const Span& span, const juce::String& trackName) {
    const juce::String from = span.source == Span::Source::Comp   ? "the whole comp"
                              : span.source == Span::Source::Clip ? "this clip"
                                                                  : "the track's audio";
    return "Create adds a new track below " + trackName + ", made from " + from + ".";
}

} // namespace

bool MainComponentMakeASound::open(MainComponent& mc, const Span& span, juce::Rectangle<int> screenArea,
                                   juce::Component* trigger, juce::Component* returnFocus) {
    auto& state = stateOf(mc, mc.makeASound_);
    // Asked again while it is up (the key, with the panel focused): that closes it, like every popover's trigger.
    if (state.slot.isOpen()) {
        close(mc);
        return true;
    }
    const auto* track = mc.timelineDoc.getTrack(span.track);
    if (track == nullptr)
        return false;
    auto session = std::make_shared<Session>();
    session->span = span;
    session->returnFocus = returnFocus;
    session->sourceName = track->name;
    state.session = session;

    juce::Component::SafePointer<MainComponent> safe(&mc);
    const bool started = MainComponentRenderToAudio::flatten(
        mc, span.track, span.startBeat, span.endBeat,
        [safe, session](bool ok, const synth::maincomponent::AudioTake& file) {
            if (ok)
                session->file = file;
            auto* host = safe.getComponent();
            auto* panel = host != nullptr ? panelForTest(*host) : nullptr;
            if (panel != nullptr)
                panel->setReady(ok, ok ? juce::String() : juce::String("Could not prepare the sound."));
        });
    if (!started) {
        state.session.reset();
        return false;
    }

    synth::ui::PopoverOptions options;
    options.trigger = trigger;
    options.escapeFocus = returnFocus;
    // After Create the keys go back where the panel was asked from, so the next one reaches the timeline. A header is
    // looked up by track: the one that opened the panel may have been rebuilt.
    options.findEscapeFocus = [safe, session,
                               opener = juce::Component::SafePointer<juce::Component>(trigger)]() -> juce::Component* {
        if (!session->created)
            return opener != nullptr ? opener.getComponent() : session->returnFocus.getComponent();
        if (session->returnFocus == nullptr && safe != nullptr)
            safe->timelinePanel.focusTrackRow(session->span.track);
        return session->returnFocus.getComponent();
    };
    options.closeOnUndo = true;
    const auto sentence = whatCreateMakes(span, session->sourceName);
    state.slot.open(
        [safe, session, sentence] {
            auto panel = std::make_unique<synth::ui::MakeASoundPanel>(sentence);
            panel->onListen = [safe](Kind kind) {
                if (auto* host = safe.getComponent())
                    listen(*host, kind);
            };
            panel->onCreate = [safe](Kind kind) {
                if (auto* host = safe.getComponent())
                    create(*host, kind);
            };
            panel->onClosing = [safe, weak = std::weak_ptr<Session>(session)] {
                auto* host = safe.getComponent();
                auto held = weak.lock();
                if (host != nullptr && held != nullptr && held->listened) {
                    host->audioEngine.getSoundPreview().stop();
                    held->listened = false;
                }
            };
            return panel;
        },
        screenArea, &mc, options);
    if (auto* panel = panelForTest(mc)) {
        panel->focusFirstTile(); // a popover opens without the keyboard: arrows and Enter would reach nothing
        if (!session->file.wavFile.getFullPathName().isEmpty())
            panel->setReady(true); // the flatten finished before the panel could open
    }
    return true;
}

void MainComponentMakeASound::close(MainComponent& mc) {
    if (mc.makeASound_ == nullptr)
        return;
    auto& state = stateOf(mc, mc.makeASound_);
    state.slot.close();
}

synth::ui::MakeASoundPanel* MainComponentMakeASound::panelForTest(MainComponent& mc) {
    if (mc.makeASound_ == nullptr)
        return nullptr;
    return dynamic_cast<synth::ui::MakeASoundPanel*>(stateOf(mc, mc.makeASound_).slot.content());
}

juce::File MainComponentMakeASound::flattenedFileForTest(MainComponent& mc) {
    auto& state = stateOf(mc, mc.makeASound_);
    return state.session != nullptr ? state.session->file.wavFile : juce::File();
}

int MainComponentMakeASound::listenCountForTest(MainComponent& mc) {
    auto& state = stateOf(mc, mc.makeASound_);
    return state.session != nullptr ? state.session->listenCount : 0;
}

namespace {

// The beats' frames in a file flattened from `span`: what a slice cut falls back to.
std::vector<std::int64_t> beatFrames(const synth::TempoMapData& tempo, const Span& span, double rate) {
    std::vector<std::int64_t> frames;
    const double from = tempo.secondsFromBeat(span.startBeat);
    for (double beat = std::floor(span.startBeat) + 1.0; beat < span.endBeat; beat += 1.0)
        frames.push_back((std::int64_t)std::llround((tempo.secondsFromBeat(beat) - from) * rate));
    return frames;
}

// A comp's segment edges as frames, when the span is a comp made of several: none otherwise.
std::vector<std::int64_t> compEdgeFrames(const synth::Track& track, const synth::TempoMapData& tempo, const Span& span,
                                         double rate) {
    std::vector<std::int64_t> frames;
    if (span.source != Span::Source::Comp)
        return frames;
    const double from = tempo.secondsFromBeat(span.startBeat);
    if (track.soloLane.isValid())
        return frames;
    const auto addEdge = [&](double beat) {
        if (beat > span.startBeat && beat < span.endBeat)
            frames.push_back((std::int64_t)std::llround((tempo.secondsFromBeat(beat) - from) * rate));
    };
    std::optional<double> lastEnd;
    for (const auto& clip : track.clips) {
        if (!synth::comesFromTakeLane(track, clip))
            continue;
        if (lastEnd && *lastEnd >= clip.startBeat) { // a seam, once: a comp's ends at its cut, a longer one is by hand
            const bool compSeam = *lastEnd - clip.startBeat <= synth::kCompCrossfadeBeats + 1.0e-6;
            addEdge(compSeam ? *lastEnd : (*lastEnd + clip.startBeat) / 2.0);
        } else if (lastEnd) {
            addEdge(*lastEnd);
            addEdge(clip.startBeat);
        }
        lastEnd = clip.startBeat + clip.lengthBeats;
    }
    return frames;
}

struct Sliced {
    juce::AudioBuffer<float> audio;
    double rate = 0.0;
    std::vector<synth::makeasound::Slice> slices;
};

// The flattened file and where it gets cut; no slices when it cannot be read or is silent.
Sliced sliceFlattened(MainComponent& mc, const synth::TempoMapData& tempo, const Span& span, const juce::File& wav) {
    Sliced out;
    const auto* track = mc.getTimelineDoc().getTrack(span.track);
    if (track != nullptr && synth::makeasound::readSound(wav, out.audio, out.rate))
        out.slices = synth::makeasound::planSlices(out.audio, out.rate, compEdgeFrames(*track, tempo, span, out.rate),
                                                   beatFrames(tempo, span, out.rate));
    return out;
}

// One WAV per slice beside the project's takes; none (and nothing left behind) when one cannot be written.
template <typename ChooseFiles>
std::vector<synth::maincomponent::AudioTake> writeSliceFiles(const Sliced& sliced, ChooseFiles&& chooseFiles) {
    std::vector<synth::maincomponent::AudioTake> written;
    for (const auto& slice : sliced.slices) {
        synth::maincomponent::AudioTake take;
        if (!chooseFiles(take, written) ||
            !synth::makeasound::writeSound(take.wavFile, synth::makeasound::sliceAudio(sliced.audio, slice),
                                           sliced.rate)) {
            for (const auto& file : written)
                file.wavFile.deleteFile();
            take.wavFile.deleteFile();
            return {};
        }
        written.push_back(take);
    }
    return written;
}

// A clip over the span whose notes play the slices where they were cut from.
void addSliceClip(synth::TimelineDoc& doc, synth::TrackId track, const Span& span, const Sliced& sliced,
                  const synth::TempoMapData& tempo, const juce::String& name) {
    const auto clip = doc.addClip(track, span.startBeat, span.endBeat - span.startBeat, name);
    const double from = tempo.secondsFromBeat(span.startBeat);
    const auto beatOf = [&](std::int64_t frame) {
        return tempo.beatFromSeconds(from + (double)frame / sliced.rate) - span.startBeat;
    };
    for (size_t i = 0; i < sliced.slices.size(); ++i) {
        synth::MidiNote note;
        note.startBeat = std::max(0.0, beatOf(sliced.slices[i].start));
        note.lengthBeats = beatOf(sliced.slices[i].end) - note.startBeat;
        note.pitch = synth::makeasound::kFirstSliceKey + (int)i;
        note.velocity = 127; // the slices' own level
        doc.addNote(clip, note);
    }
}

} // namespace

void MainComponentMakeASound::listen(MainComponent& mc, Kind kind) {
    auto& state = stateOf(mc, mc.makeASound_);
    if (state.session == nullptr || !state.session->file.wavFile.existsAsFile())
        return;
    auto& preview = mc.audioEngine.getSoundPreview();
    ++state.session->listenCount;
    state.session->listened = true;
    if (kind == Kind::NewClip) {
        preview.play(state.session->file.wavFile, false);
        return;
    }
    juce::AudioBuffer<float> audio;
    if (kind == Kind::Slices) {
        const auto sliced = sliceFlattened(mc, mc.audioEngine.getTransport().getTempoMap(), state.session->span,
                                           state.session->file.wavFile);
        if (!sliced.slices.empty())
            audio = synth::makeasound::previewSlices(sliced.audio, sliced.slices, sliced.rate);
    } else {
        audio =
            synth::makeasound::renderNotes(state.session->file.wavFile, kind, kListenNotes, preview.getSampleRate());
    }
    if (audio.getNumSamples() > 0)
        preview.playRendered(std::move(audio));
}

namespace {

// The new track's name, "<source> grains" and the like, numbered when taken.
juce::String nameForNewTrack(const synth::TimelineDoc& doc, const juce::String& sourceName, Kind kind) {
    std::vector<juce::String> names;
    for (const auto& track : doc.getTracks())
        names.push_back(track.name);
    return synth::uniqueNameAmong(sourceName + " " + synth::makeasound::trackNameSuffix(kind), names);
}

int indexOfTrack(const synth::TimelineDoc& doc, synth::TrackId id) {
    const auto& tracks = doc.getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i)
        if (tracks[(size_t)i].id == id)
            return i;
    return -1;
}

} // namespace

// The track is built the way the Add Track > Instrument menu builds a Sampler track (Track In, the Sampler, the
// default chain, boxed into one macro), but with the Sampler already holding the file and its mode, so an undo
// snapshot taken afterwards has them; then moved to sit right under the source. One recorded change.
bool MainComponentMakeASound::buildTrack(MainComponent& mc, const Span& span, const juce::File& wav, Kind kind) {
    auto sampler = std::unique_ptr<juce::AudioProcessor>(synth::AIStateMapper::createModule("Sampler").release());
    auto* module = dynamic_cast<SamplerModule*>(sampler.get());
    const auto* source = mc.timelineDoc.getTrack(span.track);
    if (module == nullptr || source == nullptr || !synth::makeasound::configureSampler(*module, wav, kind)) {
        mc.statusBar.showMessage("Could not make a sound from this clip");
        return false;
    }
    const auto name = nameForNewTrack(mc.timelineDoc, source->name, kind);
    auto staged = std::make_shared<std::unique_ptr<juce::AudioProcessor>>(std::move(sampler));
    bool built = false;
    const MainComponent::TrackGrowInScope growIn(mc);
    const bool pushed = mc.undoManager.recordGraphTimelineAndMacroChange(
        mc.audioEngine.getGraph(), mc.timelineDoc, mc.graphEditor.getMacros(), [&] {
            built = mc.buildInstrumentTrackBody(staged, name, false, {}, {}).has_value();
            if (!built)
                return;
            const auto newTrack = mc.timelineDoc.getTracks().back().id;
            const int below = indexOfTrack(mc.timelineDoc, span.track) + 1;
            if (below > 0)
                mc.timelineDoc.moveTrack(newTrack, below);
        });
    mc.reconcileTimelineAfterGraphChange();
    mc.statusBar.showMessage(pushed && built ? "Made " + name : "Could not make a sound from this clip");
    return pushed && built;
}

// The same new-track-under-the-source as Render to audio, holding the flattened file. One recorded change.
bool MainComponentMakeASound::buildClipTrack(MainComponent& mc, const Span& span,
                                             const synth::maincomponent::AudioTake& file) {
    const auto* source = mc.timelineDoc.getTrack(span.track);
    if (source == nullptr) {
        mc.statusBar.showMessage("Could not make a sound from this clip");
        return false;
    }
    MainComponentRenderToAudio::Item item;
    item.source = span.track;
    item.sourceName = source->name;
    item.trackName = nameForNewTrack(mc.timelineDoc, source->name, Kind::NewClip);
    item.colour = source->colourArgb;
    item.startBeat = span.startBeat;
    item.endBeat = span.endBeat;
    item.file = file;
    bool built = false;
    const MainComponent::TrackGrowInScope growIn(mc);
    const bool pushed = mc.undoManager.recordGraphTimelineAndMacroChange(
        mc.audioEngine.getGraph(), mc.timelineDoc, mc.graphEditor.getMacros(), [&] {
            built = MainComponentRenderToAudio::addRenderedTrack(mc, item);
            mc.graphEditor.updateComponents();
        });
    mc.reconcileTimelineAfterGraphChange();
    mc.statusBar.showMessage(pushed && built ? "Made " + item.trackName : "Could not make a sound from this clip");
    return pushed && built;
}

// The Sampler track Create builds for an instrument, plus the clip that replays the slices. One recorded change.
bool MainComponentMakeASound::buildSlicesTrack(MainComponent& mc, const Span& span, const juce::File& wav) {
    const auto tempo = mc.audioEngine.getTransport().getTempoMap();
    const auto sliced = sliceFlattened(mc, tempo, span, wav);
    const auto* source = mc.timelineDoc.getTrack(span.track);
    if (source == nullptr || sliced.slices.empty()) {
        mc.statusBar.showMessage("There is nothing to slice in this sound");
        return false;
    }
    const auto files = writeSliceFiles(
        sliced, [&mc](auto& take, const auto& written) { return mc.chooseTakeFiles(take, written, "slice"); });
    juce::StringArray paths;
    for (const auto& file : files)
        paths.add(file.wavFile.getFullPathName());
    const auto discard = [&files, &mc] {
        for (const auto& file : files)
            file.wavFile.deleteFile();
        mc.statusBar.showMessage("Could not make a sound from this clip");
        return false;
    };
    auto sampler = std::unique_ptr<juce::AudioProcessor>(synth::AIStateMapper::createModule("Sampler").release());
    auto* module = dynamic_cast<SamplerModule*>(sampler.get());
    if (module == nullptr || !synth::makeasound::configureSliceSampler(*module, paths, sliced.rate))
        return discard();
    const auto name = nameForNewTrack(mc.timelineDoc, source->name, Kind::Slices);
    auto staged = std::make_shared<std::unique_ptr<juce::AudioProcessor>>(std::move(sampler));
    bool built = false;
    const MainComponent::TrackGrowInScope growIn(mc);
    const bool pushed = mc.undoManager.recordGraphTimelineAndMacroChange(
        mc.audioEngine.getGraph(), mc.timelineDoc, mc.graphEditor.getMacros(), [&] {
            built = mc.buildInstrumentTrackBody(staged, name, false, {}, {}).has_value();
            if (!built)
                return;
            const auto newTrack = mc.timelineDoc.getTracks().back().id;
            addSliceClip(mc.timelineDoc, newTrack, span, sliced, tempo, name);
            const int below = indexOfTrack(mc.timelineDoc, span.track) + 1;
            if (below > 0)
                mc.timelineDoc.moveTrack(newTrack, below);
        });
    mc.reconcileTimelineAfterGraphChange();
    if (!pushed || !built)
        return discard();
    mc.statusBar.showMessage("Made " + name);
    return true;
}

bool MainComponentMakeASound::create(MainComponent& mc, Kind kind) {
    auto& state = stateOf(mc, mc.makeASound_);
    const auto session = state.session;
    if (session == nullptr || !session->file.wavFile.existsAsFile())
        return false;
    const auto& wav = session->file.wavFile;
    const bool built = kind == Kind::NewClip  ? buildClipTrack(mc, session->span, session->file)
                       : kind == Kind::Slices ? buildSlicesTrack(mc, session->span, wav)
                                              : buildTrack(mc, session->span, wav, kind);
    if (!built)
        return false;
    session->kept = kind != Kind::Slices; // the slices are their own files
    session->created = true;
    state.slot.closeReturningFocus();
    return true;
}

void MainComponentMakeASound::keepPanelForTest(
    std::function<void(std::unique_ptr<juce::Component>, juce::Rectangle<int>)> keep) {
    auto& hook = synth::ui::test_hooks::popoverLauncherForTest();
    if (!keep) {
        hook = nullptr;
        return;
    }
    hook = [keep = std::move(keep)](std::unique_ptr<juce::Component> content, juce::Rectangle<int> area) {
        keep(std::move(content), area);
        return static_cast<juce::CallOutBox*>(nullptr);
    };
}
