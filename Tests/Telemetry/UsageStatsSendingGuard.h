#pragma once

#include "Telemetry/UsageStatsChoice.h"

namespace synth::test {

// Makes this process count as a release build (or not) for one test; puts the previous answer back.
struct UsageStatsSendingGuard {
    explicit UsageStatsSendingGuard(bool allow = true) { synth::telemetry::allowUsageStatsSendingForProcess(allow); }
    ~UsageStatsSendingGuard() { synth::telemetry::allowUsageStatsSendingForProcess(previous); }
    const bool previous = synth::telemetry::isUsageStatsSendingAllowed();
};

} // namespace synth::test
