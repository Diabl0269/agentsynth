#pragma once

// The All EQs window's "Scan song" over the open project
// (docs/architecture/channel-listening.md#scanning-the-whole-song).

#include "UI/ModuleViews/EQScan/EqClashScan.h"
#include <functional>
#include <memory>

class AppUndoManager;
class AudioEngine;

namespace synth {
class TimelineDoc;
struct TransportNudgeState;
} // namespace synth

/** What the scan needs of MainComponent. Everything referred to must outlive the scan. */
struct ClashScanHost {
    AudioEngine& engine;
    synth::TimelineDoc& doc;
    AppUndoManager& undo;
    synth::TransportNudgeState& nudge;
    bool& renderInProgress; // MainComponent's one flag for "an offline render owns the engine"
    std::function<bool()> isRecording;
    std::function<void()> settle;    // records a tempo or loop edit not yet a step, and publishes the timeline
    std::function<void()> loopMoved; // the views that draw the loop
};

std::unique_ptr<synth::ui::EqClashScan> makeMainComponentClashScan(ClashScanHost host);
