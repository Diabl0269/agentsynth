// EQCompareLayer.cpp -- one timer drives everything: it takes the newest frame, eases the picture, steps the labels
// and moves the tip. It runs only while something is compared or still leaving, and repaints only when the picture
// changed.

#include "EQCompareLayer.h"

#include "EQClashLabel.h"
#include "EQCompareText.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ScrolledOutOfView.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kLayerHz = 60;
constexpr double kSilentMs = 400.0;   // a gap this long in every channel is a stop, not a rest between notes
constexpr double kRangeTipMs = 350.0; // the pointer rests on a range this long before it is read
constexpr float kLongestName = 110.0f;

juce::String shortened(const juce::String& name) {
    const juce::Font font(juce::FontOptions(11.0f));
    if (juce::GlyphArrangement::getStringWidth(font, name) <= kLongestName)
        return name;
    auto cut = name;
    while (cut.length() > 1 && juce::GlyphArrangement::getStringWidth(font, cut + "...") > kLongestName)
        cut = cut.dropLastCharacters(1);
    return cut.trimEnd() + "...";
}
} // namespace

struct EQCompareLayer::Shown {
    Shown(EQCompareLayer& layer, std::int64_t key)
        : label(key)
        , fade({&label})
        , glide(layer) {}
    EQClashLabel label;
    FadeVisibility fade;
    KeyedPointTween glide; // one each: a shared one restarts its clock for every label
    juce::Rectangle<float> rest;
    float frequencyX = 0.0f; // where its frequency was when it was placed
};

EQCompareLayer::EQCompareLayer(EQCurveComponent& curve, std::shared_ptr<EQCompareModel> model)
    : curve_(curve)
    , model_(std::move(model))
    , tip_(std::make_unique<EQClashTip>()) {
    setComponentID("eqCompareLayer");
    setInterceptsMouseClicks(false, true);
    addChildComponent(*tip_);
    curve_.paintBehindCurve = [this](juce::Graphics& g, float w, float h) {
        look_.paint(g, w, h, synth::theme::themeOf(*this).colors);
    };
    curve_.onViewMoved = [this] { followView(); };
    curve_.addMouseListener(this, false);
    model_->addListener(this);
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        juce::StringArray texts;
        for (const auto* label : getLabels())
            texts.add(label->getText());
        into.setProperty("labels", texts.joinIntoString(" | "));
        into.setProperty("labelCount", texts.size());
        into.setProperty("compared", (int)model_->compared().size());
        into.setProperty("listening", model_->isListening());
        into.setProperty("sounding", model_->frame() != nullptr &&
                                         std::any_of(model_->frame()->compared.begin(), model_->frame()->compared.end(),
                                                     [](const auto& channel) { return channel.sounding; }));
        into.setProperty("clashes", (int)clashes_.size());
        into.setProperty("tip", tip_->isShown() ? tip_->getText() : juce::String());
    });
}

EQCompareLayer::~EQCompareLayer() {
    stopTimer();
    model_->setActive(false);
    model_->removeListener(this);
    curve_.removeMouseListener(this);
    curve_.paintBehindCurve = nullptr;
    curve_.onViewMoved = nullptr;
    curve_.setHelpTipHidden(false);
    // A label that holds the focus would hand it to a sibling while they are being destroyed.
    for (auto& [key, shown] : shown_)
        shown->label.setWantsKeyboardFocus(false);
}

void EQCompareLayer::resized() {
    // The plot itself moved: the labels go with it, they do not travel.
    for (auto& [key, shown] : shown_)
        shown->glide.clear();
}

bool EQCompareLayer::canBeSeen() const {
    const auto* peer = getPeer();
    return isShowing() && peer != nullptr && !peer->isMinimised() && !isScrolledOutOfView(*this);
}

void EQCompareLayer::compareChanged() { follow(); }

void EQCompareLayer::follow() {
    if (stepping_)
        return;
    if (!isShowing()) {
        stopTimer();
        model_->setActive(false);
        curve_.setHelpTipHidden(false);
        return;
    }
    if (!isTimerRunning() && (!model_->compared().empty() || !look_.isEmpty() || !shown_.empty())) {
        lastTickMs_ = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(kLayerHz);
    }
}

void EQCompareLayer::timerCallback() {
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = tickMs(now - lastTickMs_);
    lastTickMs_ = now;
    const bool seen = canBeSeen() && !paused_;
    model_->setActive(seen);
    if (seen)
        step(dt, motionMs(EQCompareLook::kEaseMs, 0.0) > 0.0);
}

void EQCompareLayer::stepForTest(double ms) {
    model_->setActive(true);
    step(ms, motionMs(EQCompareLook::kEaseMs, 0.0) > 0.0);
}

void EQCompareLayer::step(double dtMs, bool animate) {
    const juce::ScopedValueSetter<bool> guard(stepping_, true);
    model_->poll();
    readClashes();
    silentMs_ = heard_ ? 0.0 : silentMs_ + dtMs;
    restingMs_ += dtMs;

    if (namesClashes_)
        stepLabels(dtMs, animate);
    const auto hot = target();
    std::optional<EQCompareLook::Hot> lit;
    if (hot)
        lit = EQCompareLook::Hot{hot->ids, hot->lowHz, hot->highHz};
    const auto channels = comparedChannels();
    if (look_.step(model_->frame(), channels, clashes_, lit, dtMs, animate))
        curve_.repaint();
    updateTip(hot);

    std::erase_if(leaving_, [](const auto& gone) { return !gone->fade.isFading(); });
    if (channels.empty() && look_.isEmpty() && shown_.empty() && leaving_.empty())
        stopTimer();
}

std::vector<EQCompareLook::Channel> EQCompareLayer::comparedChannels() const {
    std::vector<EQCompareLook::Channel> channels;
    for (const auto& id : model_->compared())
        if (const auto* row = model_->track(id))
            channels.push_back({id, row->colour});
    return channels;
}

void EQCompareLayer::readClashes() {
    std::vector<CompareClash> found, sounding;
    heard_ = false;
    if (const auto* frame = model_->frame()) {
        heard_ = frame->edited.sounding;
        for (const auto& channel : frame->compared) {
            if (!model_->isTicked(channel.id) || model_->track(channel.id) == nullptr)
                continue;
            heard_ = heard_ || channel.sounding;
            for (const auto& clash : channel.clashes) {
                found.push_back({channel.id, clash.frequencyHz, clash.lowHz, clash.highHz, clash.strength});
                if (channel.sounding && frame->edited.sounding)
                    sounding.push_back(found.back());
            }
        }
    }
    clashes_ = groupCompareClashes(std::move(found));
    // The red falls away with the spectra, but a clash that is only dying down earns no name.
    named_ = groupCompareClashes(std::move(sounding));
}

juce::StringArray EQCompareLayer::namesOf(const std::vector<juce::String>& ids) const {
    juce::StringArray names;
    for (const auto& id : ids)
        if (const auto* row = model_->track(id))
            names.add(shortened(row->name));
    return names;
}

// Everything a label must not cover, in this component's coordinates (the curve's own).
std::vector<juce::Rectangle<float>> EQCompareLayer::obstacles() const {
    std::vector<juce::Rectangle<float>> boxes;
    const float s = curve_.dotScale();
    const auto plot = curve_.plotArea();
    const float radius =
        (EQCurveComponent::kHandleRadius + EQCurveComponent::kDotActiveGrow + EQCurveComponent::kDotHaloWidth) * s;
    const auto& bands = curve_.getBands();
    bool anyOn = false;
    for (int band = 0; band < (int)bands.size(); ++band)
        if (bands[(size_t)band].enabled) {
            anyOn = true;
            boxes.push_back(
                juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(curve_.getDrawnBandPosition(band)));
        }
    if (moreDots)
        for (const auto centre : moreDots())
            boxes.push_back(juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(centre));
    for (const int band : curve_.getReadoutBands()) {
        // The readout stands above its dot, or below it near the top: both are kept clear.
        const auto dot = curve_.getDrawnBandPosition(band);
        boxes.push_back(juce::Rectangle<float>(190.0f * s, 2.0f * 36.0f * s).withCentre(dot));
    }
    for (const float db : {-24.0f, -12.0f, 0.0f, 12.0f, 24.0f})
        boxes.push_back({plot.getX(), curve_.yForDb(db) - 7.0f * s, 31.0f * s, 14.0f * s});
    if (!anyOn)
        boxes.push_back(juce::Rectangle<float>(200.0f * s, 20.0f * s)
                            .withCentre({plot.getCentreX(), plot.getCentreY() + 16.0f * s}));
    return boxes;
}

void EQCompareLayer::stepLabels(double dtMs, bool animate) {
    CompareLabelRoom room;
    room.plot = curve_.plotArea();
    room.obstacles = obstacles();
    room.height = (float)EQClashLabel::kHeight;
    room.xForHz = [this](float hz) { return curve_.xForFreq(hz); };
    room.widthOf = [this](const CompareLabel& label) {
        return EQClashLabel::widthFor(compareLabelText(namesOf(label.ids()), label.frequencyHz));
    };
    room.isCompared = [this](const juce::String& id) { return model_->isTicked(id) && model_->track(id) != nullptr; };
    room.silent = silentMs_ >= kSilentMs;
    for (const auto& [key, shown] : shown_)
        if (shown->label.isPointedAt() || shown->label.hasKeyboardFocus(false))
            room.pinned.push_back(key);
    // Zoomed in, a clash out of view has no name on the plot: it would stand at the edge, over another frequency.
    const auto outOfView = [&](const auto& clash) {
        const float x = curve_.xForFreq(clash.frequencyHz);
        return curve_.isZoomed() && (x < room.plot.getX() || x > room.plot.getRight());
    };
    auto inView = named_;
    std::erase_if(inView, outOfView);
    std::erase_if(labels_.labels, outOfView);
    labels_ = stepCompareLabels(std::move(labels_), inView, room, dtMs);

    std::vector<std::int64_t> gone;
    for (const auto& [key, shown] : shown_)
        if (std::none_of(labels_.labels.begin(), labels_.labels.end(), [k = key](const auto& l) { return l.key == k; }))
            gone.push_back(key);
    for (const auto key : gone)
        retire(key);

    for (const auto& label : labels_.labels) {
        auto& slot = shown_[label.key];
        const bool isNew = slot == nullptr;
        if (isNew) {
            slot = std::make_unique<Shown>(*this, label.key);
            auto& made = *slot;
            made.fade.setFadeOutMs(EQCompareLook::kEaseMs);
            made.glide.onDirty = [this, &made](juce::Rectangle<int>) { placeLabel(made); };
            made.label.onAddBand = [this, &made] { addBandAt(made.label.frequencyHz()); };
            made.label.onStep = [this, &made](int direction) { stepFocus(made.label, direction); };
            made.label.onHotChanged = [&made] { made.label.repaint(); };
            addChildComponent(made.label);
            tip_->toFront(false);
        }
        const auto names = namesOf(label.ids());
        const auto* first = model_->track(label.members.front().id);
        slot->label.show(compareLabelText(names, label.frequencyHz), first != nullptr ? first->colour : juce::Colour(),
                         label.frequencyHz,
                         compareTipText(names, model_->channels().editedName, label.lowHz, label.highHz, true, false));
        if (!isNew && slot->rest != label.box && animate) {
            const auto from = slot->glide.drawnAt(0, slot->rest.getPosition());
            slot->rest = label.box;
            slot->glide.retarget(0, from, label.box.getPosition());
        }
        slot->rest = label.box;
        slot->frequencyX = curve_.xForFreq(label.frequencyHz);
        placeLabel(*slot);
        if (isNew)
            slot->fade.setShown(true);
    }

    int order = 0; // Tab and the arrows go left to right, whatever row a label is on
    for (auto* label : getLabels()) {
        label->setComponentID("eqClash:" + juce::String(order));
        label->setExplicitFocusOrder(++order);
    }
}

void EQCompareLayer::placeLabel(Shown& shown) {
    const auto at = shown.glide.drawnAt(0, shown.rest.getPosition());
    shown.label.setBounds(shown.rest.withPosition(at).toNearestInt().expanded(EQClashLabel::kRingRoom));
}

void EQCompareLayer::followView() {
    for (const auto& label : labels_.labels)
        if (const auto at = shown_.find(label.key); at != shown_.end()) {
            auto& shown = *at->second;
            const float x = curve_.xForFreq(label.frequencyHz);
            shown.rest.translate(x - std::exchange(shown.frequencyX, x), 0.0f);
            placeLabel(shown);
        }
}

void EQCompareLayer::retire(std::int64_t key) {
    const auto at = shown_.find(key);
    auto leaving = std::move(at->second);
    shown_.erase(at);
    if (leaving->label.hasKeyboardFocus(false))
        moveFocusFrom(leaving->label);
    leaving->label.setWantsKeyboardFocus(false);
    leaving->label.setComponentID({});
    leaving->fade.setShown(false);
    leaving_.push_back(std::move(leaving));
}

// The nearest label takes over, else the curve: the keys never fall to nothing.
void EQCompareLayer::moveFocusFrom(EQClashLabel& leaving) {
    EQClashLabel* nearest = nullptr;
    const auto distance = [&leaving](const EQClashLabel& l) { return std::abs(l.getX() - leaving.getX()); };
    for (auto* label : getLabels())
        if (label != &leaving && (nearest == nullptr || distance(*label) < distance(*nearest)))
            nearest = label;
    if (nearest != nullptr)
        nearest->grabKeyboardFocus();
    else
        curve_.grabKeyboardFocus();
}

std::vector<EQClashLabel*> EQCompareLayer::getLabels() const {
    std::vector<EQClashLabel*> labels;
    for (const auto& [key, shown] : shown_)
        labels.push_back(&shown->label);
    std::sort(labels.begin(), labels.end(), [](const auto* a, const auto* b) {
        return a->frequencyHz() != b->frequencyHz() ? a->frequencyHz() < b->frequencyHz() : a->key() < b->key();
    });
    return labels;
}

// The clash being pointed at: the label under the pointer, the range it rests on, else the label with the focus.
std::optional<EQCompareLayer::Target> EQCompareLayer::target() const {
    const auto fromLabel = [this](std::int64_t key, bool byKeyboard) -> std::optional<Target> {
        for (const auto& label : labels_.labels)
            if (label.key == key)
                return Target{label.ids(), label.lowHz, label.highHz, byKeyboard, label.box};
        return std::nullopt;
    };
    for (const auto& [key, shown] : shown_)
        if (shown->label.isPointedAt())
            return fromLabel(key, false);
    const auto plot = curve_.axisArea();
    if (pointer_ && restingMs_ >= kRangeTipMs &&
        look_.isOnClash(*pointer_ - plot.getPosition(), plot.getWidth(), plot.getHeight())) {
        const float hz = curve_.freqAtX(pointer_->x);
        for (const auto& clash : clashes_)
            if (hz >= clash.lowHz && hz <= clash.highHz)
                return Target{clash.ids, clash.lowHz, clash.highHz, false,
                              juce::Rectangle<float>(1.0f, 12.0f).withCentre(*pointer_)};
    }
    for (const auto& [key, shown] : shown_)
        if (shown->label.hasKeyboardFocus(false))
            return fromLabel(key, true);
    return std::nullopt;
}

void EQCompareLayer::updateTip(const std::optional<Target>& hot) {
    curve_.setHelpTipHidden(hot.has_value()); // one tip at a time on the plot
    if (!hot) {
        tip_->say({}, {});
        return;
    }
    const auto& bands = curve_.getBands();
    const bool full = std::all_of(bands.begin(), bands.end(), [](const auto& band) { return band.enabled; });
    tip_->say(compareTipText(namesOf(hot->ids), model_->channels().editedName, hot->lowHz, hot->highHz, hot->byKeyboard,
                             full),
              hot->at);
}

void EQCompareLayer::mouseMove(const juce::MouseEvent& e) {
    const auto at = e.getEventRelativeTo(this).position;
    const bool arrived = !pointer_.has_value();
    // A dot under the pointer is being edited, not read about.
    pointer_ = curve_.hitTestBand(at) >= 0 ? std::nullopt : std::make_optional(at);
    const auto plot = curve_.axisArea();
    // Once a range is being read, moving along it keeps the tip.
    if (arrived || restingMs_ < kRangeTipMs || !pointer_ ||
        !look_.isOnClash(at - plot.getPosition(), plot.getWidth(), plot.getHeight()))
        restingMs_ = 0.0;
}

void EQCompareLayer::mouseExit(const juce::MouseEvent&) { pointer_.reset(); }
void EQCompareLayer::mouseDown(const juce::MouseEvent&) { pointer_.reset(); }

void EQCompareLayer::stepFocus(const EQClashLabel& from, int direction) {
    const auto labels = getLabels();
    const auto at = std::find(labels.begin(), labels.end(), &from);
    const auto next = (at - labels.begin()) + direction;
    if (at != labels.end() && next >= 0 && next < (std::ptrdiff_t)labels.size())
        labels[(size_t)next]->grabKeyboardFocus();
}

// A Bell lands on the clash at 0 dB and takes the keys, so the next arrow already turns it down.
void EQCompareLayer::addBandAt(float frequencyHz) {
    if (curve_.addBellAt(frequencyHz) >= 0)
        curve_.grabKeyboardFocus();
}

} // namespace synth::ui
