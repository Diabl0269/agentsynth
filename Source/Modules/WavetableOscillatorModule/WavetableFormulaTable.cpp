// WavetableFormulaTable.cpp -- building a formula's table, the workers that build long ones, and the tables made
// lately.
#include "WavetableFormulaTable.h"
#include "Modules/Shapes/ShapeFormulaGrid.h"
#include "Project/DeferredAssetLoads.h"
#include "WavetableOscillatorModule.h"
#include <deque>
#include <juce_events/juce_events.h>
#include <mutex>

namespace wavetable {

namespace {

using Module = WavetableOscillatorModule; // its built-in tables' frame count and loudness are a formula's too

constexpr double kQuickWork = 500000; // sines: at most 10 ms, less than a frame of the display

int framesFor(const synth::shapes::ShapeFormula& formula) { return formula.usesW() ? Module::kBuiltInFrames : 1; }

// Tables that took a worker, by their text. Undo, paste and a rebuilt graph make a new oscillator with a formula that
// was playing a moment ago: it has its table at once instead of a gap.
class RecentTables {
public:
    TablePtr find(const juce::String& formula) {
        const std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& table : tables_)
            if (table->name == formula)
                return table;
        return nullptr;
    }
    void add(TablePtr table) {
        const std::lock_guard<std::mutex> lock(mutex_);
        tables_.push_front(std::move(table));
        if (tables_.size() > kKept)
            tables_.pop_back();
    }

private:
    static constexpr size_t kKept = 8;
    std::mutex mutex_;
    std::deque<TablePtr> tables_;
};

RecentTables& recentTables() {
    static RecentTables tables;
    return tables;
}

} // namespace

struct PendingFormulaTable::Workers {
    juce::ThreadPool pool{juce::ThreadPoolOptions{}.withThreadName("Formula table").withNumberOfThreads(2)};
};

TablePtr buildFormulaTable(const synth::shapes::ShapeFormula& formula, const std::atomic<bool>* cancelled) {
    const int numFrames = framesFor(formula);
    std::vector<double> xs((size_t)kFrameSize), ws((size_t)numFrames, 0.0);
    for (int i = 0; i < kFrameSize; ++i)
        xs[(size_t)i] = -1.0 + 2.0 * i / kFrameSize;
    for (int f = 1; f < numFrames; ++f)
        ws[(size_t)f] = (double)f / (numFrames - 1);
    const auto cycles = synth::shapes::ShapeFormulaGrid(formula).evaluate(xs, ws, cancelled);
    if (cycles.empty())
        return nullptr;

    TableBuilder builder;
    std::vector<float> cosAmp((size_t)kMaxHarmonic + 1, 0.0f), sinAmp((size_t)kMaxHarmonic + 1, 0.0f);
    auto table = TableBuilder::allocate(numFrames, formula.getText(), {});
    for (int f = 0; f < numFrames; ++f) {
        builder.analyseFrame(cycles.data() + (size_t)f * (size_t)kFrameSize, cosAmp.data(), sinAmp.data());
        builder.renderFrame(*table, f, cosAmp.data(), sinAmp.data(), kMaxHarmonic);
    }
    TableBuilder::normalise(*table);
    TableBuilder::normaliseLoudness(*table, Module::kBuiltInTargetRms, Module::kBuiltInMaxPeak);
    return TablePtr(std::move(table));
}

// Shared by the oscillator, the worker and the message that brings the table back. The worker touches only this, so an
// oscillator deleted meanwhile is harmless. `install` belongs to the message thread.
struct PendingFormulaTable::Request {
    Request(const synth::shapes::ShapeFormula& f, Install i)
        : formula(f)
        , install(std::move(i)) {}

    // Whoever comes first builds, the other waits for it: a render that cannot wait for a busy worker builds here.
    TablePtr table() {
        const std::lock_guard<std::mutex> lock(building);
        if (built == nullptr && !cancelled.load())
            if ((built = buildFormulaTable(formula, &cancelled)) != nullptr)
                recentTables().add(built);
        return built;
    }

    const synth::shapes::ShapeFormula formula;
    Install install;
    std::atomic<bool> cancelled{false};
    std::mutex building; // guards built
    TablePtr built;
};

PendingFormulaTable::PendingFormulaTable() = default;

// The threads go last and with the last oscillator that used them; what they still build was cancelled, so they stop.
PendingFormulaTable::~PendingFormulaTable() { cancel(); }

void PendingFormulaTable::cancel() {
    if (request_ != nullptr)
        request_->cancelled.store(true);
    request_.reset();
}

// While a project opens on screen its own worker makes the table, so the project counts as loading until it is there.
TablePtr PendingFormulaTable::start(const synth::shapes::ShapeFormula& formula, const void* owner, Install install) {
    cancel();
    if (synth::shapes::ShapeFormulaGrid(formula).work(kFrameSize, framesFor(formula)) <= kQuickWork)
        return buildFormulaTable(formula);
    if (auto table = recentTables().find(formula.getText()))
        return table;

    request_ = std::make_shared<Request>(formula, std::move(install));
    const auto arrive = [this, request = std::weak_ptr<Request>(request_)] {
        // Not cancelled means `this` is alive. A finished request is not request_ any more, and a newer one may be.
        const auto held = request.lock();
        if (held != nullptr && !held->cancelled.load() && held == request_)
            finish();
    };
    if (auto* loads = synth::DeferredAssetLoads::active()) {
        loads->enqueue(synth::DeferredAssetLoads::Kind::Wavetable, owner, [request = request_, arrive] {
            request->table();
            return synth::DeferredAssetLoads::Install(arrive);
        });
        return nullptr;
    }
    if (workers_ == nullptr)
        workers_ = std::make_unique<juce::SharedResourcePointer<Workers>>();
    (*workers_)->pool.addJob([request = request_, arrive] {
        if (request->table() != nullptr)
            juce::MessageManager::callAsync(arrive);
    });
    return nullptr;
}

void PendingFormulaTable::finish() {
    if (request_ == nullptr)
        return;
    const auto request = std::move(request_);
    if (auto table = request->table(); table != nullptr && request->install)
        request->install(std::move(table));
}

} // namespace wavetable
