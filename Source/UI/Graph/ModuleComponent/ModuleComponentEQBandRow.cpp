// ModuleComponentEQBandRow.cpp -- see ModuleComponentEQBandRow.h. The card's Freq / Gain / Q sliders (and the MIDI
// Learn entry of the selected chip's power button) are bound to one band's parameters at a time, so every card feature
// that finds a knob through `sliders` / `sliderParams` (mod dots, rings, automation, MIDI Learn) sees the selected
// band's parameter.
#include "ModuleComponentEQBandRow.h"
#include "ModuleComponentInternal.h"
#include "Modules/Snapshots/RestingValue.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardHeightGlide.h"
#include "UI/Graph/CardBody/LaneHairline.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/ModuleViews/EQBandKinds.h"
#include <algorithm>

namespace {
// The Main lane's three knobs are large and even across the lane; the dial is the slider's box less its value box.
constexpr int kKnobLabelHeight = 20;
constexpr int kKnobWidth = 84;
constexpr int kRowKnobHeight = 84;
constexpr int kTextBoxWidth = 64;
constexpr int kTextBoxHeight = 20;
constexpr double kKnobGlideMs = 120.0;
constexpr const char* kFieldSuffix[3] = {"Freq", "Gain", "Q"};

juce::RangedAudioParameter* fieldParam(ParametricEQModule& eq, int band, int field) {
    const auto id = "band" + juce::String(band + 1) + kFieldSuffix[field];
    for (auto* p : eq.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            return ranged;
    return nullptr;
}

juce::RangedAudioParameter* onParam(ParametricEQModule& eq, int band) {
    const auto id = "band" + juce::String(band + 1) + "On";
    for (auto* p : eq.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            return ranged;
    return nullptr;
}
} // namespace

ModuleComponent::EqBandRow::EqBandRow(ModuleComponent& card, ParametricEQModule& eq, EQCurveComponent& curve)
    : card_(card)
    , eq_(eq)
    , curve_(curve)
    , slideUpdater_(&card) {
    // The selection starts on the lowest band that is on, so the knobs show a band that sounds.
    const auto& bands = curve_.getBands();
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b)
        if (bands[(size_t)b].enabled) {
            curve_.setSelectedBand(b);
            break;
        }
    boundBand_ = std::max(0, curve_.getSelectedBand());

    strip_ = std::make_unique<synth::ui::EQBandStrip>(curve_);
    strip_->setComponentID("eqCardStrip");
    strip_->onPreferredHeightChanged = [safe = juce::Component::SafePointer<ModuleComponent>(&card_)] {
        if (safe == nullptr)
            return;
        if (!safe->updateLayoutGliding())
            safe->owner.handleModuleResized(safe.getComponent());
        safe->repaint();
    };
    card_.addAndMakeVisible(strip_.get());

    for (int f = 0; f < kFields; ++f) {
        auto* knob = newKnob();
        knobs_[(size_t)f] = knob;
        card_.sliders.add(knob);
        card_.sliderParams.add(nullptr);
        knob->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, kTextBoxWidth, kTextBoxHeight);
        card_.addAndMakeVisible(knob);
        knob->addMouseListener(&card_, false);

        auto* label = card_.adoptBespokeWidget(new juce::Label(kFieldSuffix[f], kFieldSuffix[f]));
        labels_[(size_t)f] = label;
        card_.sliderLabels.add(label);
        label->setJustificationType(juce::Justification::centred);
        card_.addAndMakeVisible(label);
    }

    title_ = card_.adoptBespokeWidget(new juce::Label("eqLaneTitle", "Band"));
    synth::cardbody::styleLaneTitle(*title_);
    outTitle_ = card_.adoptBespokeWidget(new juce::Label("eqOutTitle", "Out"));
    synth::cardbody::styleLaneTitle(*outTitle_);
    outTitle_->setJustificationType(juce::Justification::centred); // over its three dials
    titleRule_ = card_.adoptBespokeWidget(new synth::cardbody::LaneHairline());
    outTitleRule_ = card_.adoptBespokeWidget(new synth::cardbody::LaneHairline());
    laneDivider_ = card_.adoptBespokeWidget(new synth::cardbody::LaneHairline());
    for (auto* part : {(juce::Component*)title_, (juce::Component*)titleRule_, (juce::Component*)outTitle_,
                       (juce::Component*)outTitleRule_, (juce::Component*)laneDivider_})
        card_.addAndMakeVisible(part);

    glide_ = std::make_unique<synth::ui::KeyedPointTween>(*knobs_[0]);
    glide_->onDirty = [this](juce::Rectangle<int>) { applyGlideFrame(); };

    bind(boundBand_);
    curve_.addListener(this);
}

ModuleComponent::EqBandRow::~EqBandRow() {
    slide_.stop();
    if (alive_)
        curve_.removeListener(this);
}

void ModuleComponent::EqBandRow::shutdown(bool processorAlive) {
    if (!alive_)
        return;
    alive_ = false;
    slide_.stop();
    curve_.removeListener(this);
    glide_.reset();
    for (auto& attachment : attachments_) {
        if (!processorAlive)
            (void)attachment.release(); // its parameter may already be freed
        attachment.reset();
    }
}

// The selection follows the curve both ways; the knobs only move for a band, never for "no selection".
void ModuleComponent::EqBandRow::eqCurveChanged() {
    const int selected = curve_.getSelectedBand();
    if (selected >= 0 && selected != boundBand_)
        bind(selected);
    else
        refreshText();
}

// Moves the three knobs, and the power button's MIDI Learn entry, onto `band`. Each slider keeps its place in the
// card's parallel arrays: only the parameter its slot names changes, so mod dots, rings, MIDI Learn and automation
// answer for the new band. The knobs ease from the value they showed to the new band's, with nothing written to a
// parameter.
void ModuleComponent::EqBandRow::bind(int band) {
    if (!alive_)
        return;
    const int previous = boundBand_;
    // The knobs showing another band moves every cable end on this card between a knob and a chip badge: record where
    // they are drawn now, so each end glides there (the same hand-over a tab or a Drum Kit pad makes).
    if (previous != band)
        card_.glideCableEnds();
    boundBand_ = band;
    for (int f = 0; f < kFields; ++f) {
        auto* param = fieldParam(eq_, band, f);
        auto* slider = knobs_[(size_t)f];
        if (param == nullptr)
            continue;
        const auto* old = fieldParam(eq_, previous, f);
        const float shown =
            old != nullptr ? glide_->drawnAt(f, {synth::shownValueOf(*old), 0.0f}).x : synth::shownValueOf(*param);
        const int index = card_.sliders.indexOf(slider);
        if (index >= 0)
            card_.sliderParams.set(index, param);
        // The old attachment goes first: while it lives, the slider taking the new band's value would write it to the
        // band the knob just left.
        attachments_[(size_t)f].reset();
        attachments_[(size_t)f] = std::make_unique<juce::SliderParameterAttachment>(*param, *slider);
        slider->setComponentID(param->getName(100));
        slider->setTitle(param->getName(100));
        slider->setTooltip(param->getName(100));
        card_.rebindMidiLearnable(*slider, param);
        wireKnobGestures(*slider, param);
        if (previous != band) {
            glide_->retarget(f, {shown, 0.0f}, {synth::shownValueOf(*param), 0.0f}, false, kKnobGlideMs);
            applyGlideFrame();
        }
    }
    // The power button is a press, not an attachment: switching off through the curve keeps the band's chip, which
    // writing the parameter alone would not.
    if (auto* on = onParam(eq_, band))
        card_.rebindMidiLearnable(strip_->getPowerButton(), on);
    refreshText();
    card_.syncModDotButtons();
    card_.repaint();
    if (previous != band)
        card_.owner.notifyModuleContentChanged(); // the cables re-anchor to the knobs the band now shows
}

// The lane is titled after the band it shows (the type is the chip's glyph, never spelt out).
void ModuleComponent::EqBandRow::refreshText() {
    title_->setText("Band " + juce::String(boundBand_ + 1), juce::dontSendNotification);
}

// One frame of the glide: each knob shows the new band's value plus whatever distance is left.
void ModuleComponent::EqBandRow::applyGlideFrame() {
    if (!alive_ || glide_ == nullptr)
        return;
    for (int f = 0; f < kFields; ++f) {
        auto* param = fieldParam(eq_, boundBand_, f);
        if (param == nullptr)
            continue;
        const float norm = juce::jlimit(0.0f, 1.0f, glide_->drawnAt(f, {synth::shownValueOf(*param), 0.0f}).x);
        knobs_[(size_t)f]->setValue((double)param->convertFrom0to1(norm), juce::dontSendNotification);
    }
}

int ModuleComponent::EqBandRow::layoutStrip(int x, int y, int width) {
    const int h = strip_->heightForWidth(width);
    strip_->setRowsBounds({x, y, width, h});
    // A row more or fewer under the chips: the lanes stay drawn where they were and ease to their place with the card.
    if (lastStripHeight_ > 0 && h != lastStripHeight_ &&
        synth::ui::FadeVisibility::canAnimateIn(card_.getParentComponent()))
        startLaneSlide(laneOffset_ + (float)(lastStripHeight_ - h));
    lastStripHeight_ = h;
    return h;
}

void ModuleComponent::EqBandRow::startLaneSlide(float from) {
    const double ms = synth::CardHeightGlide::durationMs();
    const bool reduced = synth::ui::prefersReducedMotion();
    laneOffset_ = from;
    slide_.start(
        slideUpdater_, std::max(1.0, ms), [reduced](float t) { return reduced ? t : synth::ui::easeOutCubic(t); },
        [this, from](float e) {
            laneOffset_ = from * (1.0f - e);
            layoutLanes(origin_.x, origin_.y, lanesWidth_);
        },
        [this] {
            laneOffset_ = 0.0f;
            layoutLanes(origin_.x, origin_.y, lanesWidth_);
        });
}

// One Out knob: caption over a small dial and its value box, the cell's top-left at (x, y).
void ModuleComponent::EqBandRow::layoutOutKnob(const juce::String& name, int x, int y) {
    namespace cb = synth::cardbody;
    for (int i = 0; i < card_.sliders.size(); ++i) {
        if (!card_.sliders[i]->getComponentID().equalsIgnoreCase(name))
            continue;
        card_.sliderLabels[i]->setBounds(x, y, cb::kSmallKnobCellWidth, cb::kSmallKnobCaptionHeight);
        card_.sliders[i]->setBounds(x, y + cb::kSmallKnobCaptionHeight + cb::kSmallKnobCaptionGap,
                                    cb::kSmallKnobCellWidth, cb::kSmallKnobWidgetHeight);
        return;
    }
}

void ModuleComponent::EqBandRow::layoutLanes(int x, int y, int width) {
    namespace cb = synth::cardbody;
    origin_ = {x, y}; // the laid-out place; the drawing below trails it while the lanes slide
    lanesWidth_ = width;
    y += juce::roundToInt(laneOffset_);
    const int outSlotX = x + width - kOutLaneWidth;
    const int mainRight = outSlotX - cb::kLaneRuleWidth;
    const int bandTop = y + cb::kLaneTitleBand;

    // Main: the title and its rule over the usable width (kLaneClear off the hairline), then the three knobs spread
    // evenly right under it: the band's on/off, solo and type live on its chip in the strip above.
    const int mainX = x;
    const int mainW = mainRight - cb::kLaneClear - mainX;
    title_->setBounds(mainX, y, mainW, cb::kLaneTitleHeight);
    titleRule_->setBounds(mainX, y + cb::kLaneTitleHeight, mainW, cb::kLaneRuleWidth);
    const int colW = mainW / kFields;
    for (int f = 0; f < kFields; ++f) {
        const int colX = mainX + f * colW;
        labels_[(size_t)f]->setBounds(colX, bandTop, colW, kKnobLabelHeight);
        knobs_[(size_t)f]->setTextBoxStyle(juce::Slider::TextBoxBelow, false, kTextBoxWidth, kTextBoxHeight);
        knobs_[(size_t)f]->setBounds(colX + (colW - kKnobWidth) / 2, bandTop + kKnobLabelHeight, kKnobWidth,
                                     kRowKnobHeight);
    }

    // The hairline between the lanes, then Out: its title centred over its rule and Mix, Pan, Output in one row, their
    // dials on the same centre line as Freq, Gain and Q (so the row sits in the middle of the lane, not at its top).
    laneDivider_->setBounds(mainRight, y, cb::kLaneRuleWidth, kLaneZoneHeight);
    const int outX = outSlotX + cb::kLaneClear;
    const int outW = kOutLaneWidth - cb::kLaneClear;
    outTitle_->setBounds(outX, y, outW, cb::kLaneTitleHeight);
    outTitleRule_->setBounds(outX, y + cb::kLaneTitleHeight, outW, cb::kLaneRuleWidth);
    const int dialCentreY = bandTop + kKnobLabelHeight + (kRowKnobHeight - kTextBoxHeight) / 2;
    const int outDialTop = dialCentreY - (cb::kSmallKnobWidgetHeight - cb::kSmallKnobTextBoxHeight) / 2;
    const int outTop = outDialTop - cb::kSmallKnobCaptionGap - cb::kSmallKnobCaptionHeight;
    int cellX = outX;
    for (const char* name : {"Mix", "Pan", "Output"}) {
        layoutOutKnob(name, cellX, outTop);
        cellX += cb::kSmallKnobCellWidth + kOutCellGap;
    }
}

int ModuleComponent::EqBandRow::laneRankOf(const juce::Component* stop) const {
    for (int i = 0; i < card_.sliders.size(); ++i)
        if (card_.sliders[i] == stop) {
            const auto id = card_.sliders[i]->getComponentID();
            if (id == "Mix")
                return 100;
            if (id == "Pan")
                return 101;
            if (id == "Output")
                return 102;
        }
    for (int f = 0; f < kFields; ++f)
        if (stop == knobs_[(size_t)f])
            return f;
    return -1;
}

static_assert(synth::ui::EQBandChip::kBadgeDotDiameter == ModuleComponent::kKnobLandingDotDiameter,
              "the chip cuts its gap for the dot the cable layer draws");

void ModuleComponent::EqBandRow::setBadgedChannels(const std::vector<int>& channels) {
    std::vector<int> bands;
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b)
        for (int f = 0; f < kFields; ++f)
            if (std::find(channels.begin(), channels.end(), ParametricEQModule::bandCvChannel(b, f)) !=
                    channels.end() &&
                std::find(bands.begin(), bands.end(), b) == bands.end())
                bands.push_back(b);
    strip_->setBadgedBands(std::move(bands));
}

std::optional<juce::Point<float>> ModuleComponent::EqBandRow::anchorFor(int channel) const {
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b)
        for (int f = 0; f < kFields; ++f) {
            if (ParametricEQModule::bandCvChannel(b, f) != channel)
                continue;
            const auto* chip = strip_->getChip(b);
            // A badge on the chip's outline at its top-right corner, so the band's number and curve glyph stay whole;
            // the chip's drawn bounds glide with the strip, so the dot does too.
            const auto* eqChip = dynamic_cast<const synth::ui::EQBandChip*>(chip);
            const auto overhang = (float)synth::ui::EQBandStrip::kCrossOverhang;
            const auto local =
                eqChip != nullptr
                    ? eqChip->getPosition().toFloat() + eqChip->badgeCentre()
                    : juce::Point<float>(overhang, overhang + (float)(strip_->getHeight() - overhang) * 0.5f);
            return strip_->getPosition().toFloat() + local;
        }
    return std::nullopt;
}
