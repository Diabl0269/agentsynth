#pragma once

// WavetableFormulaTable.h -- making the table of a formula. A long formula takes up to half a second, so it is made on
// a worker while the oscillator goes on with what it had; a short one is made where it is asked for.
#include "Modules/Shapes/ShapeFormula.h"
#include "WavetableTableBuilder.h"
#include <atomic>
#include <functional>
#include <memory>

namespace wavetable {

/** The table `formula` describes, named by its text: one frame when it does not use w, else 32 across it. Any thread
 *  but the audio thread; null when `cancelled` was set before the end. */
TablePtr buildFormulaTable(const synth::shapes::ShapeFormula& formula, const std::atomic<bool>* cancelled = nullptr);

/** The one formula table an oscillator waits for. Message thread. */
class PendingFormulaTable {
public:
    using Install = std::function<void(TablePtr)>;

    PendingFormulaTable();
    ~PendingFormulaTable();

    /** Drops what was pending and starts on `formula`. A table that is quick to make, or was made lately, is returned
     *  at once and `install` is not kept; otherwise null, and `install` gets the table later on the message thread.
     *  `owner` is the oscillator, as the key of a project's load. */
    TablePtr start(const synth::shapes::ShapeFormula& formula, const void* owner, Install install);
    bool isPending() const noexcept { return request_ != nullptr; }
    /** Waits for the pending table and installs it; nothing when none is pending. */
    void finish();
    /** Nothing pending is installed after this. */
    void cancel();

private:
    struct Request;
    struct Workers;
    std::unique_ptr<juce::SharedResourcePointer<Workers>> workers_; // made for the first long formula
    std::shared_ptr<Request> request_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PendingFormulaTable)
};

} // namespace wavetable
