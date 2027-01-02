// Concern: MixerEqThumbnail's listener/cache lifecycle and its curve paint.
#include "MixerEqThumbnail.h"

#include "AppUndoManager.h"
#include "EqResponseCurve.h"
#include "UI/ModuleViews/EqBandGlide.h"
#include "UI/ModuleViews/FrequencyGrid.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

int MixerEqThumbnail::liveUnbindCallCountForTest_ = 0;

namespace {

/** " Band 2 is soloed.", " Bands 2, 5 and 7 are soloed." or " 6 bands are soloed."; empty when none is. */
juce::String soloSentence(std::uint32_t bands) {
    juce::StringArray names;
    for (int band = 0; band < ParametricEQModule::kMaxBands; ++band)
        if ((bands & ParametricEQModule::bandBit(band)) != 0)
            names.add(juce::String(band + 1));
    if (names.isEmpty())
        return {};
    if (names.size() == 1)
        return " Band " + names[0] + " is soloed.";
    if (names.size() > 3) // a tooltip is one short line
        return " " + juce::String(names.size()) + " bands are soloed.";
    const auto last = names[names.size() - 1];
    names.remove(names.size() - 1);
    return " Bands " + names.joinIntoString(", ") + " and " + last + " are soloed.";
}

} // namespace

struct MixerEqThumbnail::LastBands {
    ParametricEQModule::BandSnapshots bands{};
};

MixerEqThumbnail::MixerEqThumbnail()
    : glide_(std::make_unique<EqBandGlide>(*this))
    , lastBands_(std::make_unique<LastBands>()) {
    setInterceptsMouseClicks(true, false);
    glide_->onChange = [this] {
        recompute();
        repaint();
    };
}

MixerEqThumbnail::~MixerEqThumbnail() {
    // Same ordering as MixerFader's own destructor discipline (unbind before the module pointer
    // can go stale): cancel any queued recompute first, then drop every listener registration.
    stopTimer();
    cancelPendingUpdate();
    detachListeners();
}

void MixerEqThumbnail::setEqModule(ParametricEQModule* eq, juce::AudioProcessorGraph* graph,
                                   juce::AudioProcessorGraph::NodeID nodeId) {
    if (eq == eq_)
        return;

    stopTimer();
    cancelPendingUpdate();
    detachListeners();
    soloBands_ = 0;
    eq_ = eq;
    graph_ = graph;
    nodeId_ = nodeId;

    restorePending_ = false;
    glide_->sync(lastBands_->bands, lastOutputGainDb_, lastBands_->bands, lastOutputGainDb_,
                 false); // ends any glide of the old EQ
    if (eq_ == nullptr) {
        cachedMagnitudesDb_.clear();
        bandCount_ = 0;
        curveFlat_ = true;
        setVisible(false);
        return;
    }

    for (auto* param : eq_->getParameters())
        if (param != nullptr)
            param->addListener(this);

    lastBands_->bands = eq_->getBandSnapshots();
    lastOutputGainDb_ = eq_->getOutputGainDb();
    cachedBypassed_ = eq_->isBypassed();
    dim_.snapTo(cachedBypassed_); // a newly bound EQ is drawn as it is
    setVisible(true);
    recompute(); // synchronous, so the first paint after binding already has data
    refreshSolo();
    startTimerHz(5);
}

void MixerEqThumbnail::refreshSolo() {
    const auto solo = eq_ != nullptr ? eq_->getSoloBands() : 0u;
    if (solo == soloBands_)
        return;
    soloBands_ = solo;
    refreshBandCount();
    repaint();
}

KeyedPointTween& MixerEqThumbnail::getBandGlideForTest() noexcept { return glide_->tweenForTest(); }

void MixerEqThumbnail::detachListeners() {
    if (eq_ == nullptr)
        return;
    // Belt-and-braces (see the header's own comment): if the caller gave us liveness info and the
    // node is already gone from the graph, its parameters were freed along with it -- touching
    // eq_->getParameters() here would be the exact use-after-free this whole mechanism exists to
    // prevent. A null graph_ (no liveness info available) falls through to the unconditional
    // detach every caller got before this existed. Checked BEFORE the live-unbind counter bumps,
    // not after -- getLiveUnbindCallCountForTest() must count only a detach that actually touched
    // live parameters, or a test could pass on this defensive no-op instead of on a caller (e.g.
    // MixerInsertList::onBeforeNodeRemoved) actually unbinding before the node was freed.
    if (graph_ != nullptr && graph_->getNodeForId(nodeId_) == nullptr)
        return;
    ++liveUnbindCallCountForTest_;
    for (auto* param : eq_->getParameters())
        if (param != nullptr)
            param->removeListener(this);
}

void MixerEqThumbnail::parameterValueChanged(int, float) {
    // May land on any thread -- a CV-modulated band's resolved value is written from the audio
    // thread. The only thing this callback may safely do is coalesce onto the message thread.
    // A write the undo manager makes while it restores marks the refresh it causes as a restore (asked here, not at
    // the refresh, so a restore of something else can never make a later knob drag glide).
    if (undo_ != nullptr && juce::MessageManager::existsAndIsCurrentThread() && undo_->isRestoring())
        restorePending_ = true;
    triggerAsyncUpdate();
}

void MixerEqThumbnail::parameterGestureChanged(int, bool) {
    // No undo bracketing lives here -- the thumbnail is read-only display, not a control.
}

void MixerEqThumbnail::handleAsyncUpdate() {
    syncFromModule(restorePending_.exchange(false));
    repaint();
}

void MixerEqThumbnail::syncFromModule(bool restored) {
    if (eq_ == nullptr)
        return;
    const auto bands = eq_->getBandSnapshots();
    const float outputGainDb = eq_->getOutputGainDb();
    glide_->sync(lastBands_->bands, lastOutputGainDb_, bands, outputGainDb, restored);
    lastBands_->bands = bands;
    lastOutputGainDb_ = outputGainDb;
    recompute();
}

void MixerEqThumbnail::recompute() {
    if (eq_ == nullptr)
        return;
    // The curve is summed from the DRAWN bands, which trail the real ones while an undo or redo glides.
    const auto drawn = glide_->drawn(lastBands_->bands, lastOutputGainDb_);
    cachedMagnitudesDb_ = EqResponseCurve::compute(drawn.curve, drawn.outputGainDb);
    if (const bool bypassed = eq_->isBypassed(); bypassed != cachedBypassed_) {
        cachedBypassed_ = bypassed;
        dim_.setShown(bypassed);
        if (onBypassedChanged)
            onBypassedChanged();
    }
    refreshBandCount();
    const bool flat = std::all_of(cachedMagnitudesDb_.begin(), cachedMagnitudesDb_.end(),
                                  [](float db) { return std::abs(db) < 0.05f; });
    if (flat != curveFlat_) {
        curveFlat_ = flat;
        if (onFlatChanged)
            onFlatChanged();
    }
    ++recomputeCount_;
}

void MixerEqThumbnail::glideDimFrom(float from) {
    dim_.snapTo(from > 0.5f);
    dim_.setShown(cachedBypassed_);
}

// The count is of the real bands (not the glide's drawn ones). Tooltip and accessibility description say the same.
void MixerEqThumbnail::refreshBandCount() {
    int count = 0;
    for (const auto& band : lastBands_->bands)
        if (band.enabled)
            ++count;
    const bool changed = count != bandCount_;
    bandCount_ = count;
    const auto text = "EQ: " + juce::String(count) + (count == 1 ? " band" : " bands") + ".";
    const auto soloText = soloSentence(soloBands_);
    setTooltip(text + soloText + " Click to open.");
    setDescription(text + soloText + " Selects this channel's EQ on the canvas.");
    if (changed)
        repaint();
}

void MixerEqThumbnail::mouseUp(const juce::MouseEvent&) {
    if (onClicked)
        onClicked();
}

void MixerEqThumbnail::paint(juce::Graphics& g) {
    const float w = static_cast<float>(getWidth());
    const float h = static_cast<float>(getHeight());
    if (w <= 0.0f || h <= 0.0f || cachedMagnitudesDb_.empty())
        return;

    if (lineStyle_) {
        paintLine(g);
        return;
    }
    // No backdrop of its own: the strip behind paints the surface and, when selected, its wash.
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    const auto disabled = synth::theme::themeOf(*this).colors.textDisabled;

    // Bypassed reads dimmed -- MixerInsertList::paint's own bypassed convention (textDisabled,
    // here also at reduced alpha since this is a filled shape rather than text).
    const auto fillColour = accent.interpolatedWith(disabled, dim_.value()).withAlpha(0.4f);

    const int numPoints = (int)cachedMagnitudesDb_.size();
    const float zeroY =
        juce::jlimit(0.0f, h, FrequencyGrid::dbToY(0.0f, h, EqResponseCurve::kMinDb, EqResponseCurve::kMaxDb));

    juce::Path fillPath;
    fillPath.startNewSubPath(0.0f, zeroY);
    for (int i = 0; i < numPoints; ++i) {
        const float x = FrequencyGrid::freqToX(FrequencyGrid::indexToFreq(i, numPoints), w);
        const float y = juce::jlimit(
            0.0f, h,
            FrequencyGrid::dbToY(cachedMagnitudesDb_[(size_t)i], h, EqResponseCurve::kMinDb, EqResponseCurve::kMaxDb));
        fillPath.lineTo(x, y);
    }
    fillPath.lineTo(w, zeroY);
    fillPath.closeSubPath();

    g.setColour(fillColour);
    g.fillPath(fillPath);
    paintBadge(g);
    if (soloBands_ != 0) {
        g.setColour(accent);
        g.drawRect(getLocalBounds().toFloat().reduced(0.5f), 1.5f);
    }
}

void MixerEqThumbnail::setEqProcessor(juce::AudioProcessor* eq) { setEqModule(dynamic_cast<ParametricEQModule*>(eq)); }

void MixerEqThumbnail::setCurrent(bool current, bool animate) {
    if (animate)
        current_.setShown(current);
    else
        current_.snapTo(current);
}

void MixerEqThumbnail::paintLine(juce::Graphics& g) const {
    constexpr float kEdgeDb = 6.0f;
    constexpr float kStroke = 1.5f;
    constexpr float kBypassedOpacity = 0.55f;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto area = getLocalBounds().toFloat().reduced(0.0f, kStroke * 0.5f);
    const float opacity = 1.0f - (1.0f - kBypassedOpacity) * dim_.value();
    g.setColour(colors.border.withMultipliedAlpha(opacity));
    g.fillRect(area.withSizeKeepingCentre(area.getWidth(), 1.0f));

    const int numPoints = (int)cachedMagnitudesDb_.size();
    juce::Path line;
    for (int i = 0; i < numPoints; ++i) {
        const float x = FrequencyGrid::freqToX(FrequencyGrid::indexToFreq(i, numPoints), area.getWidth());
        const float gain = juce::jlimit(-1.0f, 1.0f, cachedMagnitudesDb_[(size_t)i] / kEdgeDb);
        const juce::Point<float> at(x, area.getCentreY() - gain * area.getHeight() * 0.5f);
        if (i == 0)
            line.startNewSubPath(at);
        else
            line.lineTo(at);
    }
    g.setColour(colors.textMuted.interpolatedWith(colors.accent, current_.value()).withMultipliedAlpha(opacity));
    g.strokePath(line, juce::PathStrokeType(kStroke, juce::PathStrokeType::curved));
}

// The band count, small, in the top-right corner; nothing while no band is on.
void MixerEqThumbnail::paintBadge(juce::Graphics& g) const {
    if (bandCount_ <= 0)
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto font = synth::theme::AppLookAndFeel::uiFont(9.0f);
    const auto text = getBadgeText();
    const int textW = juce::GlyphArrangement::getStringWidthInt(font, text);
    const auto badge = juce::Rectangle<float>((float)(getWidth() - textW - 10), 2.0f, (float)textW + 8.0f, 12.0f);
    g.setColour(colors.surface.withAlpha(0.85f));
    g.fillRoundedRectangle(badge, badge.getHeight() * 0.5f);
    g.setColour(colors.textPrimary.interpolatedWith(colors.textDisabled, dim_.value()));
    g.setFont(font);
    g.drawText(text, badge.toNearestInt(), juce::Justification::centred, false);
}

} // namespace synth::ui
