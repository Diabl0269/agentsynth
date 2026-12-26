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

// Shared by the oscillator, the worker and the message that brings the table back. The worker and that message touch
// only this, so an oscillator deleted meanwhile is harmless.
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

    // Off the message thread the table reaches the sound only, so the message still on its way installs it once more.
    void deliver() {
        const auto finished = table();
        const std::lock_guard<std::mutex> lock(installing);
        if (finished == nullptr || cancelled.load() || installed.load())
            return;
        install(finished);
        installed.store(juce::MessageManager::existsAndIsCurrentThread());
    }

    // Returns once an install under way has ended, so the oscillator can go after it.
    void cancel() {
        cancelled.store(true);
        const std::lock_guard<std::mutex> lock(installing);
    }

    const synth::shapes::ShapeFormula formula;
    const Install install;
    std::atomic<bool> cancelled{false}, installed{false};
    std::mutex building;   // guards built
    std::mutex installing; // held while install runs
    TablePtr built;
};

PendingFormulaTable::PendingFormulaTable() = default;

// The threads go last and with the last oscillator that used them; what they still build was cancelled, so they stop.
PendingFormulaTable::~PendingFormulaTable() { cancel(); }

std::shared_ptr<PendingFormulaTable::Request> PendingFormulaTable::swapRequest(std::shared_ptr<Request> next) {
    const std::lock_guard<std::mutex> lock(requestLock_);
    return std::exchange(request_, std::move(next));
}

std::shared_ptr<PendingFormulaTable::Request> PendingFormulaTable::currentRequest() const {
    const std::lock_guard<std::mutex> lock(requestLock_);
    return request_;
}

bool PendingFormulaTable::isPending() const {
    const auto request = currentRequest();
    return request != nullptr && !request->installed.load();
}

void PendingFormulaTable::cancel() {
    if (const auto request = swapRequest(nullptr))
        request->cancel();
}

// While a project opens on screen its own worker makes the table, so the project counts as loading until it is there.
TablePtr PendingFormulaTable::start(const synth::shapes::ShapeFormula& formula, const void* owner,
                                    const std::function<void()>& meanwhile, Install install) {
    cancel();
    if (synth::shapes::ShapeFormulaGrid(formula).work(kFrameSize, framesFor(formula)) <= kQuickWork)
        return buildFormulaTable(formula);
    if (auto table = recentTables().find(formula.getText()))
        return table;

    meanwhile();
    const auto request = std::make_shared<Request>(formula, std::move(install));
    if (const auto replaced = swapRequest(request))
        replaced->cancel(); // another thread started one since
    const auto arrive = [waiting = std::weak_ptr<Request>(request)] {
        if (const auto held = waiting.lock())
            held->deliver();
    };
    if (auto* loads = synth::DeferredAssetLoads::active()) {
        loads->enqueue(synth::DeferredAssetLoads::Kind::Wavetable, owner, [request, arrive] {
            request->table();
            return synth::DeferredAssetLoads::Install(arrive);
        });
        return nullptr;
    }
    if (workers_ == nullptr)
        workers_ = std::make_unique<juce::SharedResourcePointer<Workers>>();
    (*workers_)->pool.addJob([request, arrive] {
        if (request->table() != nullptr)
            juce::MessageManager::callAsync(arrive);
    });
    return nullptr;
}

void PendingFormulaTable::finish() {
    if (const auto request = currentRequest())
        request->deliver();
}

} // namespace wavetable
