// SamplerChrome.cpp -- construction, layout, the mode cross-fade and the gated tick. The Load Sample chooser and the
// file drop are in SamplerChromeLoad.cpp; the picker, its choosers and the undo step in InstrumentPickerRow.cpp.
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "Modules/Snapshots/RestingValue.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/GrainPicture.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/MissingSoundNotice.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerInstrumentChoices.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/CardEditorKeyButton.h"

namespace synth::ui {

namespace {

constexpr int kStripGap = 2;
constexpr int kSectionGap = 8;
constexpr int kEditMapWidth = 72;
constexpr int kEditMapGap = 6;

using synth::cardbody::kRowHeight;
using synth::cardbody::kWaveformHeight;

} // namespace

SamplerChrome::SamplerChrome(Host host, SamplerModule& sampler)
    : host_(host)
    , sampler_(sampler)
    , waveform_(sampler)
    , row_(host, sampler, sampler, {})
    , editMapButtonOwned_(std::make_unique<CardEditorKeyButton<juce::TextButton>>("Edit map"))
    , editMapButton_(*editMapButtonOwned_)
    , strip_(sampler) {
    auto& card = *host_.card;
    loadButton_.setTooltip("Load an audio file (WAV, AIFF, FLAC, Ogg) into this Sampler");
    loadButton_.onClick = [this] { launchSampleChooser(); };
    // A press on a parked cable's dot goes to the card, which starts the cable drag.
    loadButton_.declinesPress = [this](juce::Point<int> p) {
        return host_.isParkedCableDot && host_.isParkedCableDot(host_.card->getLocalPoint(&loadButton_, p));
    };
    nameLabel_.setJustificationType(juce::Justification::centredLeft);
    nameLabel_.setMinimumHorizontalScale(0.7f);
    row_.defaultCaption = [this] {
        strip_.refresh();
        return strip_.getCaptionText();
    };
    editMapButton_.setTitle("Edit map");
    synth::ui::setButtonTooltip(editMapButton_, "See and edit the recordings");
    editMapButton_.onClick = [this] { openMap(); };

    // The order is the tab order and the child order the card goldens pin.
    for (juce::Component* part :
         {(juce::Component*)&waveform_, (juce::Component*)&loadButton_, (juce::Component*)&nameLabel_})
        card.addChildComponent(*part);
    createHandles();
    createGrainPicture();
    row_.addPickerToCard();
    card.addChildComponent(editMapButton_);
    row_.addCaptionToCard();
    card.addChildComponent(strip_);

    if (auto* mode = findParameterByID(&sampler_, "playMode"))
        modeAttachment_ =
            std::make_unique<juce::ParameterAttachment>(*mode, [this](float) { applyMode(isInstrumentMode(), true); });
    refreshSampleLabel();
    applyMode(isInstrumentMode(), false);
    MissingSoundNotice::sync(notice_, sampler_, card);
    built_ = true;
}

// Over the waveform and after the Load row in the card's children; Tab's order is set by setTabAfter.
void SamplerChrome::createHandles() {
    const auto make = [this](SampleRegionHandle::Edge edge, const char* id) {
        auto* param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&sampler_, id));
        jassert(param != nullptr);
        auto handle = std::make_unique<SampleRegionHandle>(edge, sampler_, *param);
        handle->setTabAfter(&loadButton_);
        handle->onMoved = [this] {
            if (host_.cableEndsMove)
                host_.cableEndsMove();
        };
        host_.card->addChildComponent(*handle);
        if (host_.addControl)
            host_.addControl(*handle, *handle, *param, handle->getCaption());
        return handle;
    };
    startHandle_ = make(SampleRegionHandle::Edge::Start, "start");
    endHandle_ = make(SampleRegionHandle::Edge::End, "end");
    startHandle_->setPartner(endHandle_.get());
    endHandle_->setPartner(startHandle_.get());
    handleFade_ = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{startHandle_.get(), endHandle_.get()});
}

void SamplerChrome::createGrainPicture() {
    GrainPicture::Host picture;
    picture.card = host_.card;
    picture.repaint = [card = host_.card, live = host_.repaintLive](juce::Rectangle<int> area) {
        if (live)
            live(area);
        else
            card->repaint(area);
    };
    picture.overWave = [this] {
        return std::vector<juce::Component*>{startHandle_.get(), endHandle_.get(), pastEnd_.get(), notice_.get()};
    };
    picture.covered = [this] { return dragFileCount_ > 0; };
    grains_ = std::make_unique<GrainPicture>(std::move(picture), sampler_, waveform_);
}

bool SamplerChrome::hasLivePicture() const { return grains_->isShowingGrains(); }

void SamplerChrome::paintLivePicture(juce::Graphics& g) {
    if (hasLivePicture())
        grains_->paint(g);
}

void SamplerChrome::paintOverLivePicture(juce::Graphics& g) {
    if (hasLivePicture())
        grains_->paintOverlays(g);
}

void SamplerChrome::syncHandles(bool animate) {
    const bool shown = !isInstrumentMode() && sampler_.getSample() != nullptr;
    // Cables leave or rejoin with the handles; nothing to tell while the card is still being built.
    const bool moved = built_ && startHandle_->isOnWave() != shown;
    if (moved && animate && host_.cableEndsGlide)
        host_.cableEndsGlide();
    if (!shown && pastEnd_ != nullptr)
        pastEnd_->dismiss();
    startHandle_->setOnWave(shown);
    endHandle_->setOnWave(shown);
    if (animate)
        handleFade_->setShown(shown);
    else
        handleFade_->snapTo(shown);
    startHandle_->syncPosition();
    endHandle_->syncPosition();
    if (moved && host_.cableEndsMove)
        host_.cableEndsMove();
}

void SamplerChrome::setStartPastEnd(bool crossed) {
    if (pastEnd_ == nullptr) {
        if (!crossed)
            return;
        pastEnd_ = std::make_unique<PastEndNotice>();
        host_.card->addChildComponent(*pastEnd_);
        pastEnd_->setTrack(waveform_.getBounds());
    }
    pastEnd_->setCrossed(crossed);
}

void SamplerChrome::releaseBindings() {
    startHandle_->releaseBinding();
    endHandle_->releaseBinding();
}

SamplerChrome::~SamplerChrome() {
    grains_.reset();
    handleFade_.reset();
    modeAttachment_.reset();
    closeMap();
    for (auto* part : {(juce::Component*)&waveform_, (juce::Component*)&loadButton_, (juce::Component*)&nameLabel_,
                       (juce::Component*)&editMapButton_, (juce::Component*)&strip_})
        if (auto* parent = part->getParentComponent())
            parent->removeChildComponent(part);
}

bool SamplerChrome::isInstrumentMode() const {
    const auto* mode = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&sampler_, "playMode"));
    return mode != nullptr &&
           juce::roundToInt(mode->convertFrom0to1(restingValueOf(*mode))) == SamplerModule::kModeInstrument;
}

// The two sets overlap, so a mode change fades one out while the other fades in; a card that is not on screen lands
// at once.
void SamplerChrome::applyMode(bool instrument, bool animate) {
    shownInstrument_ = instrument;
    if (instrument)
        row_.refresh();
    if (animate) {
        sampleFade_.setShown(!instrument);
        instrumentFade_.setShown(instrument);
    } else {
        sampleFade_.snapTo(!instrument);
        instrumentFade_.snapTo(instrument);
    }
    syncHandles(animate);
    placeNotice();
}

void SamplerChrome::placeNotice() {
    if (notice_ != nullptr)
        notice_->setBounds(isInstrumentMode() ? strip_.getBounds() : waveform_.getBounds());
}

// The sample set keeps its old order (waveform, then the load row); the instrument set reads top to bottom: picker,
// caption, key strip. Both fill the same height.
int SamplerChrome::layout(int y, int contentX, int contentW, int narrowX, int narrowW, bool apply) {
    const int total = kWaveformHeight + kSectionGap + kRowHeight + kSectionGap;
    if (!apply)
        return y + total;

    waveform_.setBounds(contentX, y, contentW, kWaveformHeight);
    startHandle_->setTrack(waveform_.getBounds());
    endHandle_->setTrack(waveform_.getBounds());
    if (pastEnd_ != nullptr)
        pastEnd_->setTrack(waveform_.getBounds());
    const int buttonWidth = juce::jmax(96, narrowW / 2);
    const int loadY = y + kWaveformHeight + kSectionGap;
    loadButton_.setBounds(narrowX, loadY, buttonWidth, kRowHeight);
    nameLabel_.setBounds(narrowX + buttonWidth + 6, loadY, narrowW - buttonWidth - 6, kRowHeight);

    editMapButton_.setBounds(contentX + contentW - kEditMapWidth, y, kEditMapWidth, kRowHeight);
    const int captionBottom = row_.layout(y, contentX, contentW - kEditMapWidth - kEditMapGap, contentW, true);
    const int stripY = captionBottom + kStripGap;
    strip_.setBounds(contentX, stripY, contentW, y + total - kSectionGap - stripY);
    placeNotice();
    return y + total;
}

void SamplerChrome::poll() {
    if (isInstrumentMode() != shownInstrument_) // a snapshot changes the mode without telling the parameter's listeners
        applyMode(!shownInstrument_, true);
    row_.poll(); // follows an instrument that changed behind our back (undo, a project load, a restore that failed)
    if (sampler_.getSampleGeneration() != shownSampleGeneration_)
        refreshSampleLabel(); // an undo or redo swaps the sample in place, without a rebuild of the card
    startHandle_->syncPosition();
    endHandle_->syncPosition();
    grains_->poll();
    if (strip_.isVisible())
        strip_.poll();
    if (mapView_ != nullptr)
        mapView_->poll();
    if (MissingSoundNotice::sync(notice_, sampler_, *host_.card))
        placeNotice();
}

void SamplerChrome::refreshLoaded() {
    refreshSampleLabel();
    row_.refresh();
    if (MissingSoundNotice::sync(notice_, sampler_, *host_.card))
        placeNotice();
}

void SamplerChrome::refreshSampleLabel(const juce::String& fallbackMessage) {
    const juce::String name = sampler_.getSampleName();
    shownSampleGeneration_ = sampler_.getSampleGeneration();
    nameLabel_.setText(fallbackMessage.isNotEmpty() ? fallbackMessage
                                                    : (name.isEmpty() ? juce::String("(no sample)") : name),
                       juce::dontSendNotification);
    nameLabel_.setTooltip(name);
    if (handleFade_ != nullptr)
        syncHandles(true); // the fade lands at once on a card that is not on screen
    host_.card->repaint();
}

} // namespace synth::ui
