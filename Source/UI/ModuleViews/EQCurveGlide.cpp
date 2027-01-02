// EQCurveGlide.cpp -- how EQCurveComponent follows the module: the 30 Hz poll, and the glide an undo or redo gives the
// dots and the curve (EqBandGlide.h), including the cross-fade a changed band type gets. EQCurveComponent is
// declared in EQCurveComponent.h.

#include "EQCurveComponent.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"
#include "UI/Layout/PointEditing/PointZoomView.h"

#include "AppUndoManager.h"
#include "EQBandKinds.h"
#include "EQCurveHoldState.h"
#include "EQDotMetrics.h"
#include "EQDrawnResponse.h"
#include "EqBandGlide.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include <algorithm>

struct EQCurveComponent::GlideState {
    explicit GlideState(juce::Component& owner)
        : glide(owner)
        , soloEase(owner)
        , readoutEase(owner)
        , haloEase(owner)
        , switchGlide(owner) {}
    synth::ui::EqBandGlide glide;
    synth::ui::RestoreWatch restoreWatch;
    synth::ui::KeyedPointTween soloEase; // per band: (soloed, dimmed by another's solo), keyed by the band
    std::array<juce::Point<float>, ParametricEQModule::kMaxBands> soloRest{};
    synth::ui::KeyedPointTween readoutEase; // per band: (readout shown, 0), keyed by the band
    std::array<juce::Point<float>, ParametricEQModule::kMaxBands> readoutRest{};
    synth::ui::KeyedPointTween haloEase; // per band: (halo and accent ring lit, 0), keyed by the band
    std::array<juce::Point<float>, ParametricEQModule::kMaxBands> haloRest{};
    std::uint32_t soloApplied = 0;          // one bit per band
    synth::ui::KeyedPointTween switchGlide; // x: how much of switchFrom is still drawn, 1 to 0
    std::shared_ptr<const synth::ui::EQDrawnResponse> switchFrom;
    ParametricEQModule::BandSnapshots curve{}; // the bands the drawn curve is summed from
    float outputGainDb = 0.0f;

    float switchWeight() const {
        return switchFrom != nullptr ? juce::jlimit(0.0f, 1.0f, switchGlide.offsetFor(0).x) : 0.0f;
    }
};

EQCurveComponent::EQCurveComponent(ParametricEQModule& eq)
    : eqModule(eq)
    , hold_(std::make_unique<HoldState>(*this))
    , glide_(std::make_unique<GlideState>(*this)) {
    doubleClick_ = std::make_unique<synth::ui::DoubleClickPress>();
    hold_->hold.onFrame = [this] { applyKeyHold(); };
    hold_->hold.onEnd = [this] { endKeyHold(); };
    hold_->hold.speedFactor = [this](synth::ui::KeyAxis) {
        const auto& host = hold_->hold.host;
        return host.isShiftDown && host.isShiftDown() ? 0.25 : 1.0;
    };
    magnitudes.resize(numPoints, 0.0f);
    fftData.resize(fftSize * 2, 0.0f);
    spectrumMagnitudes.resize(numPoints, kSpecMinDb);
    morphFrom_.resize(numPoints, 0.0f);
    lastBands = eqModule.getBandSnapshots();
    for (size_t b = 0; b < lastBands.size(); ++b)
        morphFromType_[b] = lastBands[b].type;
    lastOutputGainDb = eqModule.getOutputGainDb();
    glide_->glide.onChange = [this] {
        recomputeMagnitudes();
        repaint();
    };
    glide_->switchGlide.onDirty = [this](juce::Rectangle<int>) {
        recomputeMagnitudes();
        repaint();
    };
    recomputeMagnitudes();
    setWantsKeyboardFocus(true);
    setTitle("EQ curve");
    setDescription("Parametric EQ response with up to 24 bands");
    synth::ui::registerEqCurve(*this);
    startTimerHz(30);
}

// A solo this curve started ends with it, so audio never stays soloed with nothing on screen to end it.
EQCurveComponent::~EQCurveComponent() {
    stopTimer();
    synth::ui::unregisterEqCurve(*this);
    // A band removed since leaves the module's solo at once, so what is left of it may be a part of what was started.
    if (ownsSolo_ && (eqModule.getSoloBands() & ~ownedSolo_) == 0)
        eqModule.clearSolo();
}

synth::ui::KeyHold& EQCurveComponent::getKeyHoldForTest() noexcept { return hold_->hold; }

synth::ui::KeyedTween<juce::Point<float>>& EQCurveComponent::getBandGlideForTest() noexcept {
    return glide_->glide.tweenForTest();
}

synth::ui::KeyedTween<juce::Point<float>>& EQCurveComponent::getTypeMorphForTest() noexcept {
    return glide_->glide.morphTweenForTest();
}

synth::ui::KeyedTween<juce::Point<float>>& EQCurveComponent::getSoloEaseForTest() noexcept { return glide_->soloEase; }

synth::ui::KeyedTween<juce::Point<float>>& EQCurveComponent::getReadoutEaseForTest() noexcept {
    return glide_->readoutEase;
}

synth::ui::KeyedTween<juce::Point<float>>& EQCurveComponent::getHaloEaseForTest() noexcept { return glide_->haloEase; }

// The readout of the hovered band (its chip too), of the band being dragged, and of a band a single-band change
// touched in the last second. Selection alone shows nothing, and a group has no single value to show.
void EQCurveComponent::holdReadout(int band) {
    if (band < 0 || band >= ParametricEQModule::kMaxBands)
        return;
    constexpr double kReadoutHoldMs = 1000.0;
    readoutHoldUntilMs_[(size_t)band] =
        (readoutClock_ ? readoutClock_() : juce::Time::getMillisecondCounterHiRes()) + kReadoutHoldMs;
    syncReadouts();
}

void EQCurveComponent::setChipHoveredBand(int band) {
    if (band == chipHoveredBand_)
        return;
    chipHoveredBand_ = band;
    syncReadouts();
}

std::vector<int> EQCurveComponent::getReadoutBands() const {
    std::vector<int> bands;
    const auto add = [&](int band) {
        if (band >= 0 && lastBands[(size_t)band].enabled && std::find(bands.begin(), bands.end(), band) == bands.end())
            bands.push_back(band);
    };
    add(hoveredBand);
    add(chipHoveredBand_);
    add(dragBand);
    const double now = readoutClock_ ? readoutClock_() : juce::Time::getMillisecondCounterHiRes();
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b)
        if (readoutHoldUntilMs_[(size_t)b] > now)
            add(b);
    return bands;
}

// The readout fades in and out like a dot's solo look: the drawn value trails the wanted one, Reduce Motion fades it,
// Animations Off lands it.
float EQCurveComponent::getReadoutLook(int band) const {
    const auto rest = glide_->readoutRest[(size_t)band];
    const float alpha = glide_->readoutEase.alphaFor(band);
    return juce::jlimit(0.0f, 1.0f, alpha < 1.0f ? rest.x * alpha : glide_->readoutEase.drawnAt(band, rest).x);
}

// A dot's halo and accent ring (hovered or selected) light and clear the same way: the drawn value trails the wanted
// one.
float EQCurveComponent::getHaloLook(int band) const {
    const auto rest = glide_->haloRest[(size_t)band];
    const float alpha = glide_->haloEase.alphaFor(band);
    return juce::jlimit(0.0f, 1.0f, alpha < 1.0f ? rest.x * alpha : glide_->haloEase.drawnAt(band, rest).x);
}

void EQCurveComponent::syncReadouts() {
    const auto wanted = getReadoutBands();
    bool changed = false;
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
        const juce::Point<float> lit(b == hoveredBand || hold_->selection.contains(b) ? 1.0f : 0.0f, 0.0f);
        const auto before = glide_->haloRest[(size_t)b];
        if (lit == before)
            continue;
        glide_->haloEase.retarget((synth::ui::KeyedPointTween::Key)b,
                                  glide_->haloEase.drawnAt((synth::ui::KeyedPointTween::Key)b, before), lit, true);
        glide_->haloRest[(size_t)b] = lit;
        changed = true;
    }
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
        const juce::Point<float> rest(std::find(wanted.begin(), wanted.end(), b) != wanted.end() ? 1.0f : 0.0f, 0.0f);
        const auto before = glide_->readoutRest[(size_t)b];
        if (rest == before)
            continue;
        glide_->readoutEase.retarget((synth::ui::KeyedPointTween::Key)b,
                                     glide_->readoutEase.drawnAt((synth::ui::KeyedPointTween::Key)b, before), rest,
                                     true);
        glide_->readoutRest[(size_t)b] = rest;
        changed = true;
    }
    if (changed)
        repaint();
}

// A dot's solo look eases between its states like any other drawn change; Reduce Motion fades it in (and lands it out)
// instead of travelling, Animations Off lands it at once.
juce::Point<float> EQCurveComponent::getSoloLook(int band) const {
    const auto rest = glide_->soloRest[(size_t)band];
    const float alpha = glide_->soloEase.alphaFor(band);
    return alpha < 1.0f ? rest * alpha : glide_->soloEase.drawnAt(band, rest);
}

// The module's solo is the truth (another curve on the same EQ, or the audio engine's owner, may change it): a solo
// this curve started drops its claim when someone else moved it. When a soloed band went off or came back (its power
// button, an undo), the solo becomes what the selection can sound now, and ends when that is nothing.
void EQCurveComponent::syncSolo() {
    std::uint32_t enabled = 0;
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b)
        if (eqModule.isBandEnabled(b))
            enabled |= ParametricEQModule::bandBit(b);
    auto solo = eqModule.getSoloBands();
    if (ownsSolo_ && solo != ownedSolo_ && solo != (ownedSolo_ & enabled))
        ownsSolo_ = false;
    if (ownsSolo_ && !hold_->box.isActive()) {
        const auto wanted = soloableSelection();
        ownsSolo_ = wanted != 0;
        ownedSolo_ = wanted;
        if (wanted != solo)
            eqModule.setSoloBands(wanted);
        solo = wanted;
    }
    if (solo == glide_->soloApplied)
        return;
    glide_->soloApplied = solo;
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
        const auto key = (synth::ui::KeyedPointTween::Key)b;
        const bool heard = (solo & ParametricEQModule::bandBit(b)) != 0;
        const juce::Point<float> rest(heard ? 1.0f : 0.0f, solo != 0 && !heard ? 1.0f : 0.0f);
        const auto before = glide_->soloRest[(size_t)b];
        if (rest == before)
            continue;
        glide_->soloEase.retarget(key, glide_->soloEase.drawnAt(key, before), rest, true);
        glide_->soloRest[(size_t)b] = rest;
    }
    repaint();
    listeners_.call([](Listener& l) { l.eqCurveChanged(); });
}

// The curve is summed from the DRAWN bands, which trail the real ones while an undo or redo glides. While a band's
// type morphs, the curve is the old one cross-faded into the new one (morphFrom_ is the curve as drawn when the type
// changed), and each dot's ring colour blends the same way.
void EQCurveComponent::recomputeMagnitudes() {
    const auto drawn = glide_->glide.drawn(lastBands, lastOutputGainDb);
    dotBands_ = drawn.dots;
    glide_->curve = drawn.curve;
    glide_->outputGainDb = drawn.outputGainDb;
    typeMorph_ = drawn.typeMorph;
    for (size_t b = 0; b < dotAlpha_.size(); ++b)
        dotAlpha_[b] = drawn.alpha[b];
    for (int i = 0; i < numPoints; ++i) {
        const float freq = synth::ui::FrequencyGrid::indexToFreq(i, numPoints);
        const float target =
            juce::jlimit(minDb, maxDb, ParametricEQModule::responseDb(drawn.curve, drawn.outputGainDb, freq));
        magnitudes[(size_t)i] = typeMorph_ > 0.0f ? target + (morphFrom_[(size_t)i] - target) * typeMorph_ : target;
    }
    drawSwitch();
}

// Zoomed in, the curve needs more points than the samples: the response itself is asked, and only the pictures a morph
// or a switch comes from, which exist as samples, are read between them.
float EQCurveComponent::drawnDbAt(double place) const {
    const double at = juce::jlimit(0.0, 1.0, place) * (double)(numPoints - 1);
    const auto lower = (size_t)juce::jmin(numPoints - 2, (int)at);
    const auto between = (float)(at - (double)lower);
    const auto read = [&](const std::vector<float>& db) {
        return lower + 1 < db.size() ? db[lower] + (db[lower + 1] - db[lower]) * between : 0.0f;
    };
    if (between < 1.0e-4f || between > 1.0f - 1.0e-4f)
        return magnitudes[lower + (between > 0.5f ? 1u : 0u)];
    const float freq = synth::ui::FrequencyGrid::xToFreq((float)place, 1.0f);
    float db = juce::jlimit(minDb, maxDb, ParametricEQModule::responseDb(glide_->curve, glide_->outputGainDb, freq));
    if (typeMorph_ > 0.0f)
        db += (read(morphFrom_) - db) * typeMorph_;
    const float weight = glide_->switchWeight();
    return weight > 0.0f ? db + (read(glide_->switchFrom->db) - db) * weight : db;
}

// Over the new EQ's drawn picture, the old one's share of it: the curve blends, a band both have travels, the others
// fade.
void EQCurveComponent::drawSwitch() {
    const float weight = glide_->switchWeight();
    if (weight <= 0.0f)
        return;
    const auto& from = *glide_->switchFrom;
    for (size_t i = 0; i < magnitudes.size() && i < from.db.size(); ++i)
        magnitudes[i] += (from.db[i] - magnitudes[i]) * weight;
    for (size_t b = 0; b < dotBands_.size(); ++b) {
        auto& now = dotBands_[b];
        const auto& old = from.dots[b];
        if (now.enabled && old.enabled) {
            const float octave = std::log2(now.freqHz);
            now.freqHz = std::exp2(octave + (std::log2(old.freqHz) - octave) * weight);
            now.gainDb += (old.gainDb - now.gainDb) * weight;
            dotAlpha_[b] += (from.alpha[b] - dotAlpha_[b]) * weight;
        } else if (now.enabled) {
            dotAlpha_[b] *= 1.0f - weight;
        } else if (old.enabled) {
            now = old;
            dotAlpha_[b] = from.alpha[b] * weight;
        }
    }
}

std::shared_ptr<const synth::ui::EQDrawnResponse> EQCurveComponent::drawnResponse() const {
    auto drawn = std::make_shared<synth::ui::EQDrawnResponse>();
    drawn->dots = dotBands_;
    drawn->alpha = dotAlpha_;
    drawn->db = magnitudes;
    return drawn;
}

void EQCurveComponent::glideFrom(std::shared_ptr<const synth::ui::EQDrawnResponse> from) {
    if (from == nullptr || synth::ui::prefersReducedMotion())
        return;
    glide_->switchFrom = std::move(from);
    glide_->switchGlide.retarget(0, {1.0f, 0.0f}, {0.0f, 0.0f});
    recomputeMagnitudes();
    repaint();
}

juce::Colour EQCurveComponent::switchedColour(int band, juce::Colour own) const {
    const float weight = glide_->switchWeight();
    if (weight <= 0.0f || !glide_->switchFrom->dots[(size_t)band].enabled)
        return own;
    const auto type = glide_->switchFrom->dots[(size_t)band].type;
    const auto before = synth::ui::eqBandKindColour(synth::theme::themeOf(*this).colors, synth::ui::eqBandKindOf(type));
    return own.interpolatedWith(before, weight);
}

synth::ui::KeyedTween<juce::Point<float>>& EQCurveComponent::getSwitchGlideForTest() noexcept {
    return glide_->switchGlide;
}

void EQCurveComponent::setUndoManager(AppUndoManager* manager) {
    undoManager_ = manager;
    glide_->restoreWatch = synth::ui::RestoreWatch(manager != nullptr ? manager->getRestoreSerial() : 0);
}

void EQCurveComponent::syncBands(const ParametricEQModule::BandSnapshots& bands, float outputGainDb, bool restored) {
    for (size_t b = 0; b < bands.size(); ++b) {
        const bool shapeChanged =
            bands[b].type != lastBands[b].type || bands[b].slopeDbPerOct != lastBands[b].slopeDbPerOct;
        if (shapeChanged) {
            if (morphFrom_.size() != magnitudes.size() || typeMorph_ <= 0.0f)
                morphFrom_ = magnitudes; // a morph already running keeps the curve it started from
            morphFromType_[b] = typeMorph_ > 0.0f ? morphFromType_[b] : dotBands_[b].type;
        } else if (typeMorph_ <= 0.0f) {
            morphFromType_[b] = bands[b].type;
        }
    }
    glide_->glide.sync(lastBands, lastOutputGainDb, bands, outputGainDb, restored, glideMoves_);
    const auto bandsBefore = lastBands;
    if (restored) { // undo brings a deleted band back selected (keys have it); redo hands the selection on as Delete
                    // did
        int turnedOn = -1;
        int offBand = -1; // the highest selected band that went
        for (size_t b = 0; b < bands.size(); ++b) {
            if (bands[b].shown && !lastBands[b].shown)
                turnedOn = (int)b;
            if (!bands[b].shown && lastBands[b].shown && hold_->selection.contains((int)b))
                offBand = std::max(offBand, (int)b);
        }
        lastBands = bands;
        if (turnedOn >= 0)
            setSelection({turnedOn}, turnedOn, turnedOn);
        else if (offBand >= 0) {
            auto rest = hold_->selection.selected(); // the others of a group stay picked, and so stay soloed
            rest.erase(std::remove_if(rest.begin(), rest.end(), [&](int b) { return !bands[(size_t)b].shown; }),
                       rest.end());
            if (rest.empty()) {
                selectNextAfterRemoval(offBand);
            } else {
                const bool kept = std::find(rest.begin(), rest.end(), selectedBand) != rest.end();
                const int cursor = kept ? selectedBand : rest.back();
                setSelection(std::move(rest), cursor, -1);
            }
        }
    }
    lastBands = bands;
    lastOutputGainDb = outputGainDb;
    recomputeMagnitudes();
    if (restored)
        revealRestored(bandsBefore);
    repaint();
    refreshAccessibilityValue();
    listeners_.call([](Listener& l) { l.eqCurveChanged(); });
}

void EQCurveComponent::timerCallback() {
    const auto bands = eqModule.getBandSnapshots();
    const float outputGainDb = eqModule.getOutputGainDb();

    // Asked on every tick, changed or not: a restore that left this EQ alone still uses up its turn, so it cannot
    // make the next ordinary edit glide.
    const bool restored = undoManager_ != nullptr &&
                          glide_->restoreWatch.take(undoManager_->isRestoring(), undoManager_->getRestoreSerial());
    if (bandsDiffer(bands, lastBands) || outputGainDb != lastOutputGainDb)
        syncBands(bands, outputGainDb, restored);

    syncSolo();
    syncReadouts(); // a band switched off, or on, elsewhere
    if (const float scale = dotScale(); scale != polledScale_) {
        polledScale_ = scale;
        repaint();
    }
    spectrumTick();
}
