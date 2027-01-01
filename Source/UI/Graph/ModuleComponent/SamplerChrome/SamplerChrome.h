#pragma once

// The Sampler card's chrome above the body: in Sample and Granular mode the waveform and the Load Sample row; in
// Instrument mode the instrument picker, a caption and the key strip. Both sets sit in the same area and cross-fade
// when the mode changes, so the card never changes height. Also the card's file drop, which turns several dropped
// recordings (or an .sfz) into an instrument.

#include "Modules/SamplerModule.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/InstrumentChrome.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/InstrumentPickerRow.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerInstrumentPicker.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerKeyStrip.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerMapView.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/ModuleViews/SampleWaveformComponent.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class AppUndoManager;

namespace synth::ui {

class GrainPicture;
class MissingSoundNotice;
class ModMatrixPicker;
class PastEndNotice;
class SampleRegionHandle;

class SamplerChrome : public InstrumentChrome {
public:
    /** The sampler must outlive this. Message thread only for every member. */
    SamplerChrome(Host host, SamplerModule& sampler);
    ~SamplerChrome() override;

    /** Places both sets of components from `y` (the card's content origin) and returns the y below the chrome. */
    int layout(int y, int contentX, int contentW, int narrowX, int narrowW, bool apply) override;
    /** The card's gated tick: follows the instrument and the sample name, and lights the sounding notes. */
    void poll() override;
    /** Re-reads the sample name and the instrument (after a project's deferred loads landed). */
    void refreshLoaded() override;
    void refreshSampleLabel(const juce::String& fallbackMessage = {}) override;
    void releaseBindings() override;
    bool hasLivePicture() const override;
    void paintLivePicture(juce::Graphics& g) override;
    void paintOverLivePicture(juce::Graphics& g) override;
    /** The grains over the wave (Granular mode). */
    GrainPicture& getGrainPicture() noexcept { return *grains_; }

    bool isInstrumentMode() const;
    /** Whether modulation has Start at or past End now (PastEndNotice, made on the first time). */
    void setStartPastEnd(bool crossed);
    /** The loaded sample's file-name label, for the card's accessibility pass. */
    juce::Label& getSampleNameLabel() noexcept { return nameLabel_; }

    // ---- File drop ----
    bool isInterestedInDrop(const juce::StringArray& files) const override;
    void dragEntered(const juce::StringArray& files) override;
    void dragLeft() override;
    /** Loads an instrument when the drop holds an .sfz or two or more recordings; false leaves a single recording to
     *  the card's Sample-mode drop. */
    bool dropFiles(const juce::StringArray& files) override;
    /** The hint over the drop highlight while two or more recordings are dragged over the card. */
    void paintDropHint(juce::Graphics& g, juce::Rectangle<int> cardBounds) const override;
    int getDragFileCount() const noexcept { return dragFileCount_; }

    // ---- Sample loading ----
    /** Replaces the sample with `file` as ONE undo step, redraws the waveform with its replace motion and reports a
     *  failure on the name label. False (the old sample stays) when the file cannot be read. */
    bool loadSampleUndoably(const juce::File& file);

    // ---- Instrument loading ----
    /** Runs `load` as ONE undo step (the instrument and the mode come back together) and reports its messages. */
    bool loadUndoably(const std::function<bool(synth::sampler::InstrumentHost&)>& load);
    /** Runs an edit of the instrument's regions as ONE undo step (see SamplerModule::editInstrumentRegions). */
    bool editRegionsUndoably(const std::vector<synth::sampler::RegionSpec>& specs);
    void openPicker() { row_.openPicker(); }
    juce::Button* editorButton() override { return isInstrumentMode() ? &editMapButton_ : nullptr; }
    /** Opens the instrument map window out of the card, or brings the open one forward. */
    void openMap();
    /** The open map's content; null while the map is closed (or when a test hook took it). */
    SamplerMapView* getMapView() const noexcept { return mapView_.getComponent(); }
    /** The notes on the caption line after the last load (errors and warnings); empty when it was clean. */
    juce::StringArray getLoadMessages() const { return row_.getLoadMessages(); }

    // ---- Parts, for tests ----
    SamplerInstrumentPicker& getPicker() noexcept { return row_.picker(); }
    SamplerKeyStrip& getKeyStrip() noexcept { return strip_; }
    juce::TextButton& getEditMapButton() noexcept { return editMapButton_; }
    juce::Label& getCaption() noexcept { return row_.caption(); }
    juce::TextButton& getLoadSampleButton() noexcept { return loadButton_; }
    SampleWaveformComponent& getWaveform() noexcept { return waveform_; }
    SampleRegionHandle& getStartHandle() noexcept { return *startHandle_; }
    SampleRegionHandle& getEndHandle() noexcept { return *endHandle_; }
    /** Null until the sampler has had a sound missing. */
    MissingSoundNotice* getMissingNotice() noexcept { return notice_.get(); }
    /** When set, openPicker() hands its list here instead of opening a call-out. */
    static std::function<void(std::unique_ptr<ModMatrixPicker>)>& pickerHookForTest() {
        return InstrumentPickerRow::pickerHookForTest();
    }

private:
    void applyMode(bool instrument, bool animate);
    void closeMap();
    void createHandles();
    /** Shows the handles while there is a sample to mark and the wave is up, and places them on their values. */
    void syncHandles(bool animate);
    void createGrainPicture();
    /** Lays the notice over the waveform, or over the key strip in Instrument mode. */
    void placeNotice();
    void launchSampleChooser();

    Host host_;
    SamplerModule& sampler_;
    SampleWaveformComponent waveform_;
    struct LoadButton : juce::TextButton {
        using juce::TextButton::TextButton;
        std::function<bool(juce::Point<int>)> declinesPress;
        bool hitTest(int x, int y) override {
            return !(declinesPress && declinesPress({x, y})) && juce::TextButton::hitTest(x, y);
        }
    };
    LoadButton loadButton_{"Load Sample..."};
    bool built_ = false;
    bool shownInstrument_ = false;
    juce::Label nameLabel_{"Sample", juce::String()};
    InstrumentPickerRow row_;
    std::unique_ptr<juce::TextButton> editMapButtonOwned_; // a CardEditorKeyButton, made in the .cpp
    juce::TextButton& editMapButton_;
    SamplerKeyStrip strip_;
    FadeVisibility sampleFade_{&waveform_, &loadButton_, &nameLabel_};
    FadeVisibility instrumentFade_{&row_.picker(), &editMapButton_, &row_.caption(), &strip_};
    std::unique_ptr<MissingSoundNotice> notice_;
    juce::Component::SafePointer<juce::DialogWindow> mapWindow_;
    juce::Component::SafePointer<SamplerMapView> mapView_;
    std::unique_ptr<juce::ParameterAttachment> modeAttachment_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::unique_ptr<SampleRegionHandle> startHandle_;
    std::unique_ptr<SampleRegionHandle> endHandle_;
    std::unique_ptr<FadeVisibility> handleFade_;
    std::unique_ptr<PastEndNotice> pastEnd_;
    std::unique_ptr<GrainPicture> grains_;
    int dragFileCount_ = 0;
    int shownSampleGeneration_ = -1;

    JUCE_DECLARE_WEAK_REFERENCEABLE(SamplerChrome)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerChrome)
};

} // namespace synth::ui
