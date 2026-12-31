// EqScanView.h -- what the All EQs window shows of a whole-song scan, as plain values its owner works out and hands
// over whole (docs/layout/visualizers.md#scanning-the-whole-song).
#pragma once

#include "EqClashScan.h"
#include <map>

namespace synth::ui {

struct EqScanButtonLook {
    bool available = false; // the app has a scan to offer; without one there is no button
    EqClashScan::State state = EqClashScan::State::Idle;
    int percent = 0;
    juce::String blocked; // why a scan is refused right now, or empty
    bool operator==(const EqScanButtonLook&) const = default;
};

struct EqScanListLook {
    juce::String edited;                // the name of the edited EQ's channel
    std::map<juce::String, int> counts; // strip uuid to its places; a strip with none is left out
    bool stale = false;
    juce::String result, note; // the lines at the foot of the list
    bool operator==(const EqScanListLook&) const = default;
};

} // namespace synth::ui
