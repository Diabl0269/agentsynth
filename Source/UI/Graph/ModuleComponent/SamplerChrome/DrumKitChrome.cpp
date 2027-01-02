// DrumKitChrome.cpp -- the Drum Kit card's top rows: which kits it offers and what its caption says.
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/MissingSoundNotice.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerInstrumentChoices.h"
#include "UI/Layout/CardEditorKeyButton.h"

namespace synth::ui {

namespace {

const char* const kDrumCategory = "Drums";
constexpr int kSectionGap = 8;
constexpr int kButtonGap = 4;
constexpr int kAvailabilityPollEvery = 8; // card ticks (about 2 Hz): the answer walks every track's graph

InstrumentChoiceOptions drumChoices() {
    InstrumentChoiceOptions options;
    options.category = kDrumCategory;
    options.offerSynthDrums = true;
    return options;
}

} // namespace

int DrumKitChrome::height() {
    return DrumKitClipKnobs::height() + synth::cardbody::kRowHeight + InstrumentPickerRow::kCaptionGap +
           InstrumentPickerRow::kCaptionHeight + kButtonGap + synth::cardbody::kRowHeight + kSectionGap;
}

DrumKitChrome::DrumKitChrome(Host host, DrumKitModule& kit)
    : kit_(kit)
    , host_(host)
    , clipKnobs_(host, kit)
    , row_(host, kit, kit, drumChoices())
    , drumMachineButtonOwned_(std::make_unique<CardEditorKeyButton<juce::TextButton>>("Drum machine"))
    , drumMachineButton_(*drumMachineButtonOwned_)
    , pads_(addDrumMachineButton(host), kit) {
    row_.addPickerToCard();
    row_.addCaptionToCard();
    row_.picker().setNoneLabel("Synth drums", "synth drums");
    row_.defaultCaption = [this] { return captionText(); };
    row_.picker().setVisible(true);
    row_.caption().setVisible(true);
    row_.refresh();

    // Picking a kit is asking to hear it: every pad plays it, in the same undo step as the load.
    row_.afterLoad = [this](bool ok) {
        if (ok && (kit_.hasRecordedKit() || kit_.isInstrumentLoadPending()))
            kit_.fillPadsWithKit();
    };
    drumMachineButton_.setComponentID("drumKitDrumMachineButton");
    drumMachineButton_.setTitle("Drum machine");
    drumMachineButton_.onClick = [this] { pressDrumMachine(); };
    refreshDrumMachineButton();
    MissingSoundNotice::sync(notice_, kit_, *host.card);
}

DrumKitChrome::~DrumKitChrome() = default;

// Joins the card before the pads area's components, so the Tab order follows the card top to bottom.
const InstrumentChrome::Host& DrumKitChrome::addDrumMachineButton(const Host& host) {
    host.card->addAndMakeVisible(drumMachineButton_);
    return host;
}

int DrumKitChrome::layout(int y, int contentX, int contentW, int /*narrowX*/, int /*narrowW*/, bool apply) {
    y = clipKnobs_.layout(y, contentX, contentW, apply);
    const int below = row_.layout(y, contentX, contentW, contentW, apply) + kButtonGap;
    const int noticeY = below + synth::cardbody::kRowHeight + kButtonGap;
    if (apply) {
        drumMachineButton_.setBounds(contentX, below, contentW, synth::cardbody::kRowHeight);
        if (notice_ != nullptr)
            notice_->setBounds(contentX, noticeY, contentW, MissingSoundNotice::kHeight);
    }
    return below + synth::cardbody::kRowHeight + kSectionGap + MissingSoundNotice::heightFor(kit_);
}

void DrumKitChrome::poll() {
    row_.poll();
    pads_.poll();
    if (kit_.padCount() != captionCount_) { // the caption counts the shown pads
        captionCount_ = kit_.padCount();
        row_.refresh();
    }
    if (++pollsSinceRefresh_ >= kAvailabilityPollEvery) {
        refreshDrumMachineButton();
        clipKnobs_.refresh();
    }
    if (MissingSoundNotice::sync(notice_, kit_, *host_.card) && host_.relayout) {
        // A leaving notice keeps its row until it has faded, so the pads never move up beneath it.
        notice_->setOnFadedOut(host_.relayout);
        if (notice_->isNeeded() || !notice_->isFading())
            host_.relayout(); // an arriving notice gets its row before it fades in
    }
}

// With a track both ways of making the beat are offered, the timeline preselected so Return keeps it; with none there
// is only one, so the press takes it.
void DrumKitChrome::pressDrumMachine() {
    if (!host_.drumMachineAvailable || !host_.drumMachineAvailable()) {
        choose(kSequencerItem);
        return;
    }
    auto menu = buildChoiceMenu();
    if (showMenuHook) {
        showMenuHook(menu);
        return;
    }
    // The button is this chrome's own, so a live button means a live chrome.
    juce::Component::SafePointer<juce::Button> alive(&drumMachineButton_);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(&drumMachineButton_).withInitiallySelectedItem(kOpenGridItem),
        [this, alive](int item) {
            if (alive != nullptr)
                choose(item);
        });
}

juce::PopupMenu DrumKitChrome::buildChoiceMenu() const {
    const bool cabled = host_.drumSequencerCabled && host_.drumSequencerCabled();
    juce::PopupMenu menu;
    menu.addItem(kOpenGridItem, "Open the drum machine");
    menu.addItem(kSequencerItem, cabled ? "Go to the Drum Sequencer" : "Add a Drum Sequencer");
    return menu;
}

void DrumKitChrome::choose(int item) {
    if (item == kOpenGridItem && host_.openDrumMachine)
        host_.openDrumMachine();
    else if (item == kSequencerItem && host_.openDrumSequencer)
        host_.openDrumSequencer();
}

// Always live. The tooltip says what a press will do.
void DrumKitChrome::refreshDrumMachineButton() {
    pollsSinceRefresh_ = 0;
    const bool track = host_.drumMachineAvailable && host_.drumMachineAvailable();
    const bool cabled = !track && host_.drumSequencerCabled && host_.drumSequencerCabled();
    drumMachineButton_.setTooltip(track    ? "Open the drum machine at the playhead, or use a Drum Sequencer"
                                  : cabled ? "Go to the Drum Sequencer that plays this kit"
                                           : "Add a Drum Sequencer that plays this kit, and go to it");
}

// What the kit does: how many of the shown pads play recordings now.
juce::String DrumKitChrome::captionText() const {
    if (!kit_.hasRecordedKit())
        return "Playing the synth drums";
    int playing = 0;
    for (int i = 0; i < kit_.padCount(); ++i)
        playing += kit_.padPlaysRecording(i) ? 1 : 0;
    return "Recordings on " + juce::String(playing) + " of " + juce::String(kit_.padCount()) + " pads";
}

} // namespace synth::ui
