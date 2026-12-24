#include "ExportAudioDialog.h"

#include "Transport/LameLocator.h"
#include "UI/Chrome/ExpandingRangeSlider.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Mixer/MixerLoudnessReadouts.h"

namespace synth::ui {

namespace {
constexpr double kSampleRates[] = {44100.0, 48000.0, 96000.0};
constexpr int kBitDepths[] = {16, 24, 32};
// This app has no time-signature concept anywhere else (see TimelineDoc) - "a bar" for the tail
// control's Bars unit is always 4 beats, the same assumption the metronome's downbeat detection
// falls back to.
constexpr double kBeatsPerBar = 4.0;
} // namespace

namespace {
// A folder path is often longer than its label: the label shows it cut off and the tooltip shows it whole.
void showPath(juce::Label& label, const juce::String& path) {
    label.setText(path, juce::dontSendNotification);
    label.setTooltip(path);
}

constexpr int kCaptionWidth = 110;
constexpr int kCaptionGap = 6; // one spacing unit between a caption and its control
} // namespace

ExportAudioDialog::ExportAudioDialog(double arrangementEndBeat, bool hasLoopRange, double loopStartBeat,
                                     double loopEndBeat, double bpm, bool projectIsSaved,
                                     const juce::File& initialDestinationDirectory,
                                     const juce::String& initialFileNameBase, bool stemsMode)
    : stemsMode_(stemsMode)
    , arrangementEndBeat_(arrangementEndBeat)
    , hasLoopRange_(hasLoopRange)
    , loopStartBeat_(loopStartBeat)
    , loopEndBeat_(loopEndBeat)
    , bpm_(bpm > 0.0 ? bpm : 120.0)
    , destination_(stemsMode_ ? initialDestinationDirectory.getChildFile(initialFileNameBase + " Stems")
                              : initialDestinationDirectory.getChildFile(initialFileNameBase + ".wav")) {
    tailSlider_ = std::make_unique<ExpandingRangeSlider>();
    addAndMakeVisible(optionsPage_);
    optionsPage_.addAndMakeVisible(formatLabel_);
    optionsPage_.addAndMakeVisible(formatBox_);
    optionsPage_.addAndMakeVisible(sampleRateLabel_);
    optionsPage_.addAndMakeVisible(sampleRateBox_);
    optionsPage_.addAndMakeVisible(bitDepthLabel_);
    optionsPage_.addAndMakeVisible(bitDepthBox_);
    optionsPage_.addAndMakeVisible(bitrateLabel_);
    optionsPage_.addAndMakeVisible(bitrateBox_);
    optionsPage_.addAndMakeVisible(tailLabel_);
    optionsPage_.addAndMakeVisible(*tailSlider_);
    optionsPage_.addAndMakeVisible(tailUnitBox_);
    optionsPage_.addAndMakeVisible(rangeLabel_);
    optionsPage_.addAndMakeVisible(wholeArrangementButton_);
    optionsPage_.addAndMakeVisible(selectionButton_);
    optionsPage_.addAndMakeVisible(fileNameLabel_);
    optionsPage_.addAndMakeVisible(fileNameEditor_);
    optionsPage_.addAndMakeVisible(destinationLabel_);
    optionsPage_.addAndMakeVisible(chooseDestinationButton_);
    optionsPage_.addAndMakeVisible(unsavedProjectTipLabel_);
    unsavedProjectTipLabel_.setVisible(!projectIsSaved);
    optionsPage_.addAndMakeVisible(exportButton_);
    optionsPage_.addAndMakeVisible(cancelButton_);

    formatBox_.addItem("WAV", 1);
    formatBox_.addItem("AIFF", 2);
    formatBox_.addItem("FLAC", 3);
    formatBox_.addItem("MP3", 4);
    formatBox_.setSelectedId(1, juce::dontSendNotification);
    for (const int kbps : kMp3BitratesKbps)
        bitrateBox_.addItem(juce::String(kbps) + " kbps", kbps);
    bitrateBox_.setSelectedId(192, juce::dontSendNotification);
    formatBox_.onChange = [this] {
        // A disabled item cannot be clicked, but a programmatic selection could still land on it.
        if (selectedFormat() == BounceFormat::Mp3 && !lameExecutable_.existsAsFile()) {
            formatBox_.setSelectedId(1, juce::sendNotificationSync);
            return;
        }
        updateBitDepthChoicesForFormat();
        updateFormatDependentRows();
        // Keep the destination's extension in step with the chosen format so the file that lands
        // on disk matches what the format picker says, without the user having to retype it. Stems
        // mode's destination is a FOLDER (each stem file gets its own extension at export time), so
        // there is no destination extension to track here.
        if (!stemsMode_) {
            destination_ = destination_.withFileExtension(fileExtensionFor(selectedFormat()));
        }
    };

    sampleRateBox_.addItem("44100 Hz", 1);
    sampleRateBox_.addItem("48000 Hz", 2);
    sampleRateBox_.addItem("96000 Hz", 3);
    sampleRateBox_.setSelectedId(2, juce::dontSendNotification); // 48 kHz default

    updateBitDepthChoicesForFormat(); // populates bitDepthBox_ for WAV, selects 24-bit
    setLameExecutable(findLameExecutable());
    updateFormatDependentRows();

    tailSlider_->setSliderStyle(juce::Slider::LinearHorizontal);
    tailSlider_->setTextBoxStyle(juce::Slider::TextBoxRight, false, 60, 20);
    tailSlider_->setRange(0.0, 30.0, 0.1);
    tailSlider_->setValue(0.0, juce::dontSendNotification);
    tailLabel_.setTooltip("Extra render time after the range ends, so reverb tails ring out");
    tailLabel_.setDescription("Type a value past the slider's end to extend it");

    tailUnitBox_.addItem("Seconds", 1);
    tailUnitBox_.addItem("Bars", 2);
    tailUnitBox_.setSelectedId(1, juce::dontSendNotification);
    tailUnitBox_.onChange = [this] { updateTailReadoutForUnit(); };

    // A group id ties these together as mutually exclusive radio buttons - JUCE handles the
    // exclusivity, nothing here has to.
    wholeArrangementButton_.setRadioGroupId(1);
    selectionButton_.setRadioGroupId(1);
    wholeArrangementButton_.setEnabled(arrangementEndBeat_ > 0.0);
    selectionButton_.setEnabled(hasLoopRange_);
    wholeArrangementButton_.onClick = [this] { updateExportButtonEnablement(); };
    selectionButton_.onClick = [this] { updateExportButtonEnablement(); };
    if (arrangementEndBeat_ > 0.0)
        wholeArrangementButton_.setToggleState(true, juce::dontSendNotification);
    else if (hasLoopRange_)
        selectionButton_.setToggleState(true, juce::dontSendNotification);

    if (stemsMode_)
        fileNameLabel_.setText("Folder name", juce::dontSendNotification);
    fileNameEditor_.setText(stemsMode_ ? initialFileNameBase + " Stems" : initialFileNameBase,
                            juce::dontSendNotification);
    fileNameEditor_.onTextChange = [this] { updateFileNameFromEditor(); };
    // juce::TextEditor consumes Escape itself before it would ever bubble to keyPressed()
    // below, so this field needs its own route to the exact same page-aware handler.
    fileNameEditor_.onEscapeKey = [this] { handleEscapeRequested(); };
    fileNameEditor_.onReturnKey = [this] { handleReturnRequested(); };
    removeHiddenTabStops(fileNameEditor_);
    showPath(destinationLabel_, destination_.getParentDirectory().getFullPathName());
    chooseDestinationButton_.onClick = [this] { chooseDestinationFolder(); };

    if (!projectIsSaved) {
        unsavedProjectTipLabel_.setText("Tip: save the project first to export straight into its own folder.",
                                        juce::dontSendNotification);
        unsavedProjectTipLabel_.setFont(unsavedProjectTipLabel_.getFont().withHeight(13.0f));
        unsavedProjectTipLabel_.setColour(juce::Label::textColourId,
                                          findColour(juce::Label::textColourId).withAlpha(0.6f));
    }

    exportButton_.onClick = [this] { beginExport(); };
    updateExportButtonEnablement();
    cancelButton_.onClick = [this] {
        if (onRequestClose)
            onRequestClose();
    };
    nameControlsForAccessibility();

    addAndMakeVisible(progressPage_);
    progressPage_.setVisible(false);
    progressPage_.addAndMakeVisible(progressStatusLabel_);
    progressPage_.addAndMakeVisible(progressBar_);
    progressPage_.addAndMakeVisible(progressCancelButton_);
    progressPage_.addChildComponent(loudnessLabel_);
    loudnessLabel_.setComponentID("exportLoudness");
    loudnessLabel_.setTooltip("The average loudness of the whole file, the number streaming services go by (many play "
                              "songs back at about -14 LUFS). Closer to 0 is louder.");
    progressCancelButton_.onClick = [this] {
        if (onCancelRender)
            onCancelRender();
    };

    setSize(440, 392);
}

ExportAudioDialog::~ExportAudioDialog() = default;

bool ExportAudioDialog::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        handleEscapeRequested();
        return true;
    }
    if (key == juce::KeyPress::returnKey) {
        handleReturnRequested();
        return true;
    }
    return false;
}

void ExportAudioDialog::handleReturnRequested() {
    // Export is the default button of the options page; the progress page has no default.
    if (!progressPageFade_.isShown() && exportButton_.isEnabled())
        beginExport();
}

void ExportAudioDialog::nameControlsForAccessibility() {
    formatBox_.setTitle("Format"); // its tooltip is set by setLameExecutable(), which knows if MP3 is usable
    sampleRateBox_.setTitle("Sample rate");
    sampleRateBox_.setTooltip("Sample rate of the exported file");
    bitDepthBox_.setTitle("Bit depth");
    bitDepthBox_.setTooltip("Bit depth of the exported file");
    bitrateBox_.setTitle("Bitrate");
    bitrateBox_.setTooltip("MP3 bitrate: higher sounds better and makes a bigger file");
    tailSlider_->setTitle("Tail length");
    tailSlider_->nameValueBox();
    tailSlider_->setTooltip(tailLabel_.getTooltip());
    tailUnitBox_.setTitle("Tail unit");
    tailUnitBox_.setTooltip("Measure the tail in seconds or in bars");
    wholeArrangementButton_.setTooltip("Bounce from the start to the end of the arrangement");
    selectionButton_.setTooltip("Bounce only the loop range");
    fileNameEditor_.setTitle(stemsMode_ ? "Folder name" : "File name");
    fileNameEditor_.setTooltip(stemsMode_ ? "Name of the folder the stems are written into"
                                          : "Name of the exported file, without its extension");
    chooseDestinationButton_.setTooltip("Choose the folder the export is written into");
    exportButton_.setTooltip("Start the export (Return)");
    cancelButton_.setTooltip("Close without exporting (Esc)");
    progressCancelButton_.setTooltip("Stop the export (Esc)");
}

void ExportAudioDialog::handleEscapeRequested() {
    if (progressPageFade_.isShown()) {
        // A render is (or was) in flight — Cancel/Close on the progress page already reads the
        // right action for whichever state that button is currently in (reportComplete() retexts
        // it to "Close" and rewires onClick to onRequestClose; see its own comment), so route
        // there instead of duplicating that state machine.
        if (progressCancelButton_.onClick)
            progressCancelButton_.onClick();
    } else if (onRequestClose) {
        onRequestClose();
    } else {
        closeHostingWindow(*this); // a dialog nobody wired still closes on Escape
    }
}

void ExportAudioDialog::updateExportButtonEnablement() {
    exportButton_.setEnabled(wholeArrangementButton_.isEnabled() || selectionButton_.isEnabled());
}

BounceFormat ExportAudioDialog::selectedFormat() const {
    switch (formatBox_.getSelectedId()) {
    case 2:
        return BounceFormat::Aiff;
    case 3:
        return BounceFormat::Flac;
    case 4:
        return BounceFormat::Mp3;
    default:
        return BounceFormat::Wav;
    }
}

void ExportAudioDialog::setLameExecutable(const juce::File& lameExecutable) {
    lameExecutable_ = lameExecutable;
    const bool available = lameExecutable_.existsAsFile();
    // Visible but disabled with the reason beside it, never a silent absence or a failure at Export.
    formatBox_.setItemEnabled(4, available);
    formatBox_.changeItemText(4, available ? "MP3" : "MP3 (needs lame)");
    formatBox_.setTooltip(available ? juce::String("File format of the exported audio") : lameInstallHint());
    if (!available && formatBox_.getSelectedId() == 4)
        formatBox_.setSelectedId(1, juce::sendNotificationSync);
}

// MP3 has a bitrate but no bit depth; every other format is the other way round.
void ExportAudioDialog::updateFormatDependentRows() {
    const bool mp3 = selectedFormat() == BounceFormat::Mp3;
    bitDepthFade_.setShown(!mp3);
    bitrateFade_.setShown(mp3);
}

void ExportAudioDialog::updateBitDepthChoicesForFormat() {
    const bool hasFloat = selectedFormat() == BounceFormat::Wav;
    const int previousId = bitDepthBox_.getSelectedId() == 0 ? 2 : bitDepthBox_.getSelectedId();
    bitDepthBox_.clear(juce::dontSendNotification);
    bitDepthBox_.addItem("16-bit", 1);
    bitDepthBox_.addItem("24-bit", 2);
    // Only WAV has a 32-bit float variant (see BounceOptions::format) - offering it elsewhere would
    // only let a user pick a combination validate() rejects at Export time.
    if (hasFloat)
        bitDepthBox_.addItem("32-bit float", 3);
    bitDepthBox_.setSelectedId(!hasFloat && previousId == 3 ? 2 : previousId, juce::dontSendNotification);
}

void ExportAudioDialog::chooseDestinationFolder() {
    // Directory-only: the file NAME is the fileNameEditor_ row's job now (item 3) - mixing a
    // full-file save chooser back in here would let the two rows disagree about what the export
    // is actually called.
    fileChooser_ = std::make_unique<juce::FileChooser>("Choose export folder", destination_.getParentDirectory());
    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
    fileChooser_->launchAsync(flags, [this](const juce::FileChooser& fc) {
        const auto dir = fc.getResult();
        if (dir != juce::File()) {
            destination_ = dir.getChildFile(destination_.getFileName());
            showPath(destinationLabel_, dir.getFullPathName());
        }
    });
}

void ExportAudioDialog::updateFileNameFromEditor() {
    // A bare base name, sanitised for the characters a filename can't hold. In file mode the
    // extension always comes from the format picker, never from what the user types here; in stems
    // mode the destination is a folder with no extension at all.
    auto base = fileNameEditor_.getText().trim();
    if (base.isEmpty())
        base = "Untitled";
    const auto legal = juce::File::createLegalFileName(base);
    destination_ = stemsMode_ ? destination_.getParentDirectory().getChildFile(legal)
                              : destination_.getParentDirectory().getChildFile(
                                    legal + "." + destination_.getFileExtension().substring(1));
}

void ExportAudioDialog::updateTailReadoutForUnit() {
    const double secondsPerBar = (60.0 / bpm_) * kBeatsPerBar;
    const bool toBars = tailUnitBox_.getSelectedId() == 2;

    // The slider always holds a value in whichever unit was selected BEFORE this call - convert
    // it to seconds first (the one currency getOptionsForTest ships), then into the new unit. This
    // is what keeps "30 seconds -> switch to Bars -> switch back to Seconds" a no-op.
    const double currentSeconds = wasBarsUnit_ ? tailSlider_->getValue() * secondsPerBar : tailSlider_->getValue();
    const double newValue = toBars ? currentSeconds / secondsPerBar : currentSeconds;
    const double defaultMax = toBars ? 30.0 / secondsPerBar : 30.0;

    tailSlider_->setRange(0.0, juce::jmax(defaultMax, newValue), toBars ? 0.01 : 0.1);
    tailSlider_->setValue(newValue, juce::dontSendNotification);
    wasBarsUnit_ = toBars;
}

void ExportAudioDialog::currentRange(double& startBeat, double& endBeat) const {
    if (selectionButton_.getToggleState() && hasLoopRange_) {
        startBeat = loopStartBeat_;
        endBeat = loopEndBeat_;
        return;
    }
    startBeat = 0.0;
    endBeat = arrangementEndBeat_;
}

BounceOptions ExportAudioDialog::getOptionsForTest() const {
    BounceOptions options;
    options.format = selectedFormat();
    options.sampleRate = kSampleRates[juce::jlimit(1, 3, sampleRateBox_.getSelectedId()) - 1];
    options.bitDepth = kBitDepths[juce::jlimit(1, 3, bitDepthBox_.getSelectedId()) - 1];
    options.mp3BitrateKbps = bitrateBox_.getSelectedId();
    options.lameExecutable = lameExecutable_;
    // BounceOptions only ever speaks seconds - Bars is purely a display convenience for the slider.
    options.tailSeconds =
        wasBarsUnit_ ? tailSlider_->getValue() * (60.0 / bpm_) * kBeatsPerBar : tailSlider_->getValue();
    // Fixed, not a control: with AudioEngine::setAutomationSlicingEnabled() off (the shipped
    // default, in both live playback and a bounce - see docs/architecture/audio-engine.md#bounceexport. Control-rate
    // slicing subsection), a render's block size doubles as its automation resolution. Exposing
    // this as a dial the user can raise for performance would silently coarsen automation with no
    // UI cue that it had; fix the granularity (make it independent of block size) before ever
    // wiring a control to it.
    options.blockSize = 512;
    options.numChannels = 2;
    currentRange(options.startBeat, options.endBeat);
    return options;
}

void ExportAudioDialog::setFormatForTest(BounceFormat format) {
    formatBox_.setSelectedId(format == BounceFormat::Mp3    ? 4
                             : format == BounceFormat::Flac ? 3
                             : format == BounceFormat::Aiff ? 2
                                                            : 1,
                             juce::sendNotificationSync);
}

void ExportAudioDialog::setMp3BitrateForTest(int kbps) { bitrateBox_.setSelectedId(kbps, juce::dontSendNotification); }

void ExportAudioDialog::setBitDepthForTest(int bitDepth) {
    const int id = bitDepth == 16 ? 1 : bitDepth == 32 ? 3 : 2;
    bitDepthBox_.setSelectedId(id, juce::dontSendNotification);
}

void ExportAudioDialog::setSampleRateForTest(double sampleRate) {
    const int id = sampleRate <= 44100.0 ? 1 : sampleRate >= 96000.0 ? 3 : 2;
    sampleRateBox_.setSelectedId(id, juce::dontSendNotification);
}

void ExportAudioDialog::setUseSelectionForTest(bool useSelection) {
    if (useSelection)
        selectionButton_.setToggleState(true, juce::sendNotificationSync);
    else
        wholeArrangementButton_.setToggleState(true, juce::sendNotificationSync);
}

void ExportAudioDialog::setDestinationForTest(const juce::File& file) {
    destination_ = file;
    showPath(destinationLabel_, destination_.getParentDirectory().getFullPathName());
    fileNameEditor_.setText(destination_.getFileNameWithoutExtension(), juce::dontSendNotification);
}

void ExportAudioDialog::triggerExportForTest() {
    if (exportButton_.onClick)
        exportButton_.onClick();
}

void ExportAudioDialog::setTailUnitBarsForTest(bool bars) {
    tailUnitBox_.setSelectedId(bars ? 2 : 1, juce::sendNotificationSync);
}

void ExportAudioDialog::setTailValueForTest(double value) { tailSlider_->setValue(value, juce::dontSendNotification); }

void ExportAudioDialog::simulateFileNameFieldEscapeForTest() {
    if (fileNameEditor_.onEscapeKey)
        fileNameEditor_.onEscapeKey();
}

juce::File ExportAudioDialog::uniquifyExistingFile(const juce::File& file) {
    // Strip a trailing " <digits>" from the base name first, so a second collision produces
    // "Take 3.wav", never "Take 2 2.wav".
    const auto ext = file.getFileExtension();
    auto base = file.getFileNameWithoutExtension();
    const auto digitsStart = base.trimCharactersAtEnd("0123456789");
    if (digitsStart != base && digitsStart.endsWithChar(' '))
        base = digitsStart.dropLastCharacters(1);

    juce::File candidate = file;
    for (int n = 2; candidate.exists(); ++n)
        candidate = file.getSiblingFile(base + " " + juce::String(n) + ext);
    return candidate;
}

void ExportAudioDialog::beginExport() {
    if (!destination_.existsAsFile()) {
        if (onExport)
            onExport(getOptionsForTest(), destination_);
        return;
    }

    // Three-way, not the OS's own overwrite-or-cancel: Save as Copy is the one arm neither the
    // format's own save panel nor a plain overwrite prompt offers. Button order is load-bearing -
    // LookAndFeel_V2::createAlertWindow maps a 3-button MessageBoxOptions as
    // button1->1, button2->2, button3(Escape)->0 - collisionPromptForTest uses the same codes.
    juce::Component::SafePointer<ExportAudioDialog> safeThis(this);
    auto onChoice = [safeThis](int result) {
        auto* self = safeThis.getComponent();
        if (self == nullptr || result == 0)
            return;
        const auto target = result == 2 ? uniquifyExistingFile(self->destination_) : self->destination_;
        if (self->onExport)
            self->onExport(self->getOptionsForTest(), target);
    };

    if (collisionPromptForTest) {
        collisionPromptForTest(onChoice);
        return;
    }

    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::WarningIcon)
                       .withTitle("File Already Exists")
                       .withMessage(destination_.getFileName() + " already exists.")
                       .withButton("Overwrite")
                       .withButton("Save as Copy")
                       .withButton("Cancel")
                       .withAssociatedComponent(this);
    juce::AlertWindow::showAsync(options, onChoice);
}

void ExportAudioDialog::showProgressPage() {
    optionsPageFade_.setShown(false);
    progressPageFade_.setShown(true);
    progressStatusLabel_.setText("Bouncing...", juce::dontSendNotification);
    progressValue_ = 0.0;
    loudnessFade_.setShown(false);
    progressCancelButton_.setButtonText("Cancel");
    progressCancelButton_.onClick = [this] {
        if (onCancelRender)
            onCancelRender();
    };
}

void ExportAudioDialog::reportProgress(double fraction) { progressValue_ = fraction; }

void ExportAudioDialog::reportComplete(bool ok, const juce::String& message) {
    juce::ignoreUnused(ok); // the message alone is what the status label shows either way
    progressValue_ = 1.0;
    progressStatusLabel_.setText(message, juce::dontSendNotification);
    progressCancelButton_.setButtonText("Close");
    progressCancelButton_.onClick = [this] {
        if (onRequestClose)
            onRequestClose();
    };
}

// Stems get no number: each is a part of the mix, and it is the mix that has a loudness to aim for.
void ExportAudioDialog::reportComplete(const BounceResult& result) {
    reportComplete(result.ok, result.message);
    if (!result.ok)
        return;
    loudnessLabel_.setText(result.integratedLufs.has_value()
                               ? "Loudness: " + loudnessText(*result.integratedLufs)
                               : juce::String("Loudness: too quiet or too short to measure"),
                           juce::dontSendNotification);
    loudnessFade_.setShown(true);
}

void ExportAudioDialog::paint(juce::Graphics& g) { g.fillAll(findColour(juce::ResizableWindow::backgroundColourId)); }

void ExportAudioDialog::resized() {
    optionsPage_.setBounds(getLocalBounds());
    progressPage_.setBounds(getLocalBounds());

    {
        auto area = optionsPage_.getLocalBounds().reduced(12);
        auto row = [&](juce::Component& label, juce::Component& control) {
            auto r = area.removeFromTop(28);
            label.setBounds(r.removeFromLeft(kCaptionWidth - kCaptionGap));
            r.removeFromLeft(kCaptionGap);
            control.setBounds(r);
            area.removeFromTop(6);
        };
        row(formatLabel_, formatBox_);
        row(sampleRateLabel_, sampleRateBox_);
        // Same slot for both: only one of the two rows is visible at a time (updateFormatDependentRows).
        const auto sharedSlot = area;
        row(bitDepthLabel_, bitDepthBox_);
        const auto below = area;
        area = sharedSlot;
        row(bitrateLabel_, bitrateBox_);
        area = below;

        auto tailRow = area.removeFromTop(28);
        tailLabel_.setBounds(tailRow.removeFromLeft(kCaptionWidth - kCaptionGap));
        tailRow.removeFromLeft(kCaptionGap);
        tailUnitBox_.setBounds(tailRow.removeFromRight(80));
        tailRow.removeFromRight(6);
        tailSlider_->setBounds(tailRow);
        area.removeFromTop(6);

        area.removeFromTop(6);
        rangeLabel_.setBounds(area.removeFromTop(20));
        area.removeFromTop(kCaptionGap);
        wholeArrangementButton_.setBounds(area.removeFromTop(24));
        area.removeFromTop(kCaptionGap);
        selectionButton_.setBounds(area.removeFromTop(24));

        area.removeFromTop(10);
        row(fileNameLabel_, fileNameEditor_);

        auto destRow = area.removeFromTop(24);
        chooseDestinationButton_.setBounds(destRow.removeFromRight(110));
        destRow.removeFromRight(6);
        destinationLabel_.setBounds(destRow);

        if (unsavedProjectTipLabel_.isVisible()) {
            area.removeFromTop(6);
            unsavedProjectTipLabel_.setBounds(area.removeFromTop(18));
        }

        auto buttonRow = area.removeFromBottom(28);
        exportButton_.setBounds(buttonRow.removeFromRight(90));
        buttonRow.removeFromRight(8);
        cancelButton_.setBounds(buttonRow.removeFromRight(90));
    }
    {
        auto area = progressPage_.getLocalBounds().reduced(12);
        progressStatusLabel_.setBounds(area.removeFromTop(40));
        progressBar_.setBounds(area.removeFromTop(24));
        area.removeFromTop(6);
        loudnessLabel_.setBounds(area.removeFromTop(24));
        progressCancelButton_.setBounds(area.removeFromBottom(28).removeFromRight(90));
    }
}

} // namespace synth::ui
