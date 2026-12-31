#include "EQSuggestModel.h"
#include "AppUndoManager.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace synth::ui {

namespace {
constexpr double kSilentSeconds = 0.6; // no sound for this long is a stop, not a rest between notes

bool sameBands(const ParametricEQModule::BandSnapshots& a, const ParametricEQModule::BandSnapshots& b) {
    return std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
        return x.type == y.type && x.enabled == y.enabled && x.freqHz == y.freqHz && x.gainDb == y.gainDb &&
               x.q == y.q && x.slopeDbPerOct == y.slopeDbPerOct;
    });
}
} // namespace

EQSuggestModel::EQSuggestModel(ParametricEQModule& eq, EqCompareSource& source, juce::String eqUuid,
                               EQCompareModel& compare)
    : eq_(&eq)
    , source_(&source)
    , uuid_(std::move(eqUuid))
    , compare_(compare)
    , own_(source.hub()) {}

EQSuggestModel::~EQSuggestModel() {
    if (eq_ != nullptr)
        eq_->clearPreview(this);
}

void EQSuggestModel::setUndoManager(const AppUndoManager* manager) {
    undo_ = manager;
    editSerial_ = manager != nullptr ? manager->getEditSerial() : 0;
    restoreSerial_ = manager != nullptr ? manager->getRestoreSerial() : 0;
}

int EQSuggestModel::freeSlots() const {
    int free = 0;
    for (int b = 0; eq_ != nullptr && b < ParametricEQModule::kMaxBands; ++b)
        free += eq_->isBandShown(b) ? 0 : 1;
    return free;
}

std::optional<EQSuggestModel::Note> EQSuggestModel::blockedBy() const {
    if (scanning_)
        return Note::Scanning;
    if (eq_ == nullptr || eq_->isChainFrozen())
        return Note::Frozen;
    if (eq_->isBypassed())
        return Note::Bypassed;
    if (eq_->isMuted())
        return Note::Muted;
    if (eq_->isPreviewShowing() && state_ != State::Showing)
        return Note::OtherWindow;
    if (freeSlots() == 0)
        return Note::Full;
    return std::nullopt;
}

bool EQSuggestModel::canHear() const {
    return eq_ != nullptr && !eq_->isChainFrozen() && !eq_->isBypassed() && !eq_->isMuted();
}

void EQSuggestModel::changed() {
    if (onChange)
        onChange();
}

void EQSuggestModel::start() {
    if (const auto why = blockedBy()) {
        if (onNote)
            onNote(*why);
        return;
    }
    // The measurement is taken after the EQ, so a preview or a solo would colour it.
    eq_->clearPreview(this);
    eq_->clearSolo();
    offers_.clear();
    state_ = State::Listening; // Waiting only once it stays silent: the words must not flash past
    silentSeconds_ = 0.0;
    bands_ = eq_->getBandSnapshots();
    ticked_ = compare_.compared();
    bandsMoved_ = false;
    setUndoManager(undo_);
    updateCurve();
    measure_.restart();
    listen();
    changed();
}

void EQSuggestModel::stop() {
    if (state_ == State::Idle)
        return;
    own_.stop();
    tap_ = nullptr;
    if (eq_ != nullptr)
        eq_->clearPreview(this);
    offers_.clear();
    state_ = State::Idle;
    changed();
}

void EQSuggestModel::listen() {
    auto tap = source_ != nullptr ? source_->outputTapFor(uuid_) : nullptr;
    if (tap == tap_)
        return;
    tap_ = std::move(tap);
    own_.setChannels({uuid_, tap_}, {});
}

void EQSuggestModel::updateCurve() {
    for (int b = 0; b < synth::kNumListenBands; ++b)
        curveDb_[(size_t)b] = ParametricEQModule::responseDb(bands_, 0.0f, synth::ListenBand::centreHz(b));
}

// An edit, a solo or a track ticked or unticked means the seconds so far describe another sound. Automation and
// modulation move the bands all the time and make no undo step: those are averaged, or it would never finish.
bool EQSuggestModel::heardSomethingElse() {
    bool other = eq_->getSoloBand() >= 0;
    const auto bands = eq_->getBandSnapshots();
    if (!sameBands(bands, bands_)) {
        bands_ = bands;
        updateCurve();
        bandsMoved_ = true;
    }
    if (undo_ == nullptr || undo_->getEditSerial() != editSerial_) {
        other = other || bandsMoved_;
        bandsMoved_ = false;
        editSerial_ = undo_ != nullptr ? undo_->getEditSerial() : 0;
    }
    auto ticked = compare_.compared();
    if (ticked != ticked_) {
        ticked_ = std::move(ticked);
        other = true;
    }
    return other;
}

void EQSuggestModel::step(double dtSeconds) {
    if (state_ == State::Idle)
        return;
    if (eq_ == nullptr) {
        stop();
        return;
    }
    if (state_ == State::Showing) {
        if (undo_ != nullptr && undo_->getRestoreSerial() != restoreSerial_)
            stop(); // the bands it was made for are gone
        return;
    }
    if (const auto why = blockedBy()) {
        stop();
        if (onNote)
            onNote(*why);
        return;
    }
    if (heardSomethingElse())
        measure_.restart();
    const auto own = own_.latest();
    if (own != nullptr && own->edited.closed)
        listen();
    measure_.add(dtSeconds, own.get(), ticked_.empty() ? nullptr : compare_.frame(), curveDb_);
    silentSeconds_ = measure_.isSounding() ? 0.0 : silentSeconds_ + dtSeconds;
    const auto next = measure_.isSounding()              ? State::Listening
                      : silentSeconds_ >= kSilentSeconds ? State::Waiting
                                                         : state_;
    if (measure_.isDone()) {
        finish();
    } else if (next != state_) {
        state_ = next;
        changed();
    }
}

void EQSuggestModel::finish() {
    own_.stop();
    tap_ = nullptr;
    measurement_ = measure_.result();
    offers_.clear();
    for (const auto& band : synth::eq::suggestBands(measurement_, freeSlots()))
        offers_.push_back({band, -1});
    if (offers_.empty()) {
        state_ = State::Idle;
        changed();
        if (onNote)
            onNote(Note::SitsWell);
        return;
    }
    state_ = State::Showing;
    amount_ = 1.0f;
    after_ = true;
    restoreSerial_ = undo_ != nullptr ? undo_->getRestoreSerial() : 0;
    followFreeSlots();
}

void EQSuggestModel::followFreeSlots() {
    if (state_ != State::Showing || applying_ || eq_ == nullptr)
        return;
    std::vector<Offer*> strongest;
    std::vector<int> before;
    for (auto& offer : offers_) {
        before.push_back(std::exchange(offer.slot, -1));
        strongest.push_back(&offer);
    }
    std::stable_sort(strongest.begin(), strongest.end(),
                     [](const auto* a, const auto* b) { return std::abs(a->band.gainDb) > std::abs(b->band.gainDb); });
    strongest.resize(std::min(strongest.size(), (size_t)freeSlots()));
    if (strongest.empty()) {
        stop();
        if (onNote)
            onNote(Note::Full);
        return;
    }
    int slot = 0;
    for (auto& offer : offers_) {
        if (std::find(strongest.begin(), strongest.end(), &offer) == strongest.end())
            continue;
        while (eq_->isBandShown(slot))
            ++slot;
        offer.slot = slot++;
    }
    if (std::equal(offers_.begin(), offers_.end(), before.begin(),
                   [](const auto& offer, int slotBefore) { return offer.slot == slotBefore; }))
        return;
    playPreview();
    changed();
}

std::vector<EQSuggestModel::Offer> EQSuggestModel::offersWithRoom() const {
    std::vector<Offer> kept;
    std::copy_if(offers_.begin(), offers_.end(), std::back_inserter(kept), [](const auto& o) { return o.slot >= 0; });
    return kept;
}

void EQSuggestModel::playPreview() {
    std::vector<synth::eq::EqSuggestedBand> bands;
    for (const auto& offer : offersWithRoom())
        bands.push_back(offer.band);
    eq_->setPreview(this, bands, after_ ? amount_ : 0.0f);
}

void EQSuggestModel::setAmount(float amount) {
    amount = juce::jlimit(0.0f, 1.0f, amount);
    if (state_ != State::Showing || eq_ == nullptr || amount == amount_)
        return;
    amount_ = amount;
    playPreview();
    changed();
}

void EQSuggestModel::setAfter(bool after) {
    if (state_ != State::Showing || eq_ == nullptr || after == after_)
        return;
    after_ = after;
    playPreview();
    changed();
}

// Each band is written whole at 0 dB before it comes on, and only then gets its gain: a free slot may still hold a cut,
// which is no straight wire even at 0 dB. The preview falls as the bands rise, over the same 20 ms.
std::vector<int> EQSuggestModel::apply() {
    std::vector<int> filled;
    if (state_ != State::Showing || eq_ == nullptr || amount_ <= 0.0f)
        return filled;
    const juce::ScopedValueSetter<bool> guard(applying_, true); // our own bands must not push our own offers out
    for (const auto& [band, slot] : offersWithRoom()) {
        if (eq_->isBandShown(slot))
            continue;
        eq_->setBandType(slot, band.type);
        eq_->setBandFreq(slot, band.freqHz);
        eq_->setBandQ(slot, band.q);
        eq_->setBandGain(slot, 0.0f);
        eq_->resetBandDynamics(slot);
        eq_->setBandEnabled(slot, true);
        eq_->setBandGain(slot, band.gainDb * amount_);
        filled.push_back(slot);
    }
    eq_->clearPreview(this);
    offers_.clear();
    state_ = State::Idle;
    return filled;
}

} // namespace synth::ui
