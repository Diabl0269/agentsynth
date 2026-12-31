// EQSuggestModel.h -- Suggest in the EQ window without its picture: it listens, holds the suggestion, and plays it
// through the module's preview. One per window. docs/layout/visualizers.md#suggesting-bands.
#pragma once

#include "EQSuggestMeasure.h"
#include "EQSuggestState.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/ModuleViews/EQCompare/EQCompareModel.h"
#include <functional>

class AppUndoManager;

namespace synth::ui {

/** Message thread only. Nothing here is saved or undone. Whatever ends a suggestion ends its preview with it, its
 *  destruction included. */
class EQSuggestModel {
public:
    using State = EQSuggestState;
    /** Why nothing was suggested, or can be. */
    enum class Note { SitsWell, Full, Frozen, Muted, Bypassed, OtherWindow, Scanning };

    /** One suggested band. Its slot is the one Apply gives it; -1 while there is no room for it. */
    struct Offer {
        synth::eq::EqSuggestedBand band;
        int slot = -1;
    };

    /** `compare` must outlive this; `source` may go first. */
    EQSuggestModel(ParametricEQModule& eq, EqCompareSource& source, juce::String eqUuid, EQCompareModel& compare);
    ~EQSuggestModel();

    /** Every user edit ends in one of its steps, which is how an edit is told from automation. Must outlive this. */
    void setUndoManager(const AppUndoManager* manager);

    /** Something other than the counted seconds changed. */
    std::function<void()> onChange;
    std::function<void(Note)> onNote;

    State state() const noexcept { return state_; }
    bool isListening() const noexcept { return state_ == State::Waiting || state_ == State::Listening; }
    double heardSeconds() const noexcept { return measure_.heardSeconds(); }

    /** True while the song is scanned: it plays too fast to listen to. */
    void setScanning(bool scanning) { scanning_ = scanning; }
    /** What stops a suggestion now, if anything does. */
    std::optional<Note> blockedBy() const;
    /** Ends any suggestion and any solo, then listens until enough has sounded. */
    void start();
    /** Ends listening or the suggestion, back to idle. */
    void stop();
    /** Moves everything on by `dtSeconds`. */
    void step(double dtSeconds);

    /** The suggestion, low to high, the bands with no room included. */
    const std::vector<Offer>& offers() const noexcept { return offers_; }
    std::vector<Offer> offersWithRoom() const;
    /** What it was made from. */
    const synth::eq::EqMeasurement& measurement() const noexcept { return measurement_; }

    /** How much of it, 0 to 1. */
    float amount() const noexcept { return amount_; }
    void setAmount(float amount);
    /** After plays the suggestion, Before the EQ as it is. */
    bool isAfter() const noexcept { return after_; }
    void setAfter(bool after);
    /** False while the EQ does not sound, so Before and After are the same. */
    bool canHear() const;
    /** The user's bands changed: the weakest offers give way, so there is always room for what is heard. */
    void followFreeSlots();

    /** Adds the suggestion to the EQ's bands and goes idle; the slots it filled. The caller brackets the undo step. */
    std::vector<int> apply();

private:
    void listen();
    void finish();
    void playPreview();
    void changed();
    bool heardSomethingElse();
    void updateCurve();
    int freeSlots() const;

    juce::WeakReference<ParametricEQModule> eq_; // an undo may delete the module before the window
    juce::WeakReference<EqCompareSource> source_;
    const juce::String uuid_;
    EQCompareModel& compare_;
    const AppUndoManager* undo_ = nullptr;

    State state_ = State::Idle;
    synth::ChannelListener own_; // the EQ's own output; never one of the compared channels
    std::shared_ptr<synth::ListenTap> tap_;
    EQSuggestMeasure measure_;
    double silentSeconds_ = 0.0;
    // What the measurement belongs to.
    ParametricEQModule::BandSnapshots bands_{};
    bool bandsMoved_ = false; // since the last undo step
    int editSerial_ = 0, restoreSerial_ = 0;
    std::vector<juce::String> ticked_;
    EQSuggestMeasure::Bands curveDb_{};

    synth::eq::EqMeasurement measurement_;
    std::vector<Offer> offers_;
    float amount_ = 1.0f;
    bool after_ = true;
    bool applying_ = false;
    bool scanning_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQSuggestModel)
};

} // namespace synth::ui
