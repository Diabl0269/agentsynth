// EQSuggest.cpp -- one timer drives everything: the listening, the dashed curve, the button's fill and the passing
// hints. It runs only while there is something to listen to, to show or to ease.

#include "EQSuggest.h"

#include "EQSuggestText.h"
#include "ShortcutManager/ShortcutManager.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintText.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/EQCompare/EQCompare.h"
#include "UI/ModuleViews/EQHintLine.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
using State = EQSuggestModel::State;
constexpr int kTimerHz = 60;
constexpr double kNoteMs = 7000.0;
constexpr double kAmountMs = 2500.0;

bool movesFreely() { return motionMs(1.0, 0.0) > 0.0; }
} // namespace

EQSuggest::EQSuggest(EQSuggestControls& controls, EQCurveComponent& curve, EQHintLine& hint, EqCompareSource& source,
                     const juce::String& eqUuid, EQCompare& compare)
    : controls_(controls)
    , curve_(curve)
    , hint_(hint)
    , compare_(compare)
    , model_(curve.getModule(), source, eqUuid, compare.getModel()) {
    controls_.button.onClick = [this] { press(); };
    controls_.button.onStateChange = [this] {
        noteBlocked();
    }; // the pointer or the keys arrive: say it before the press
    controls_.bar.onAmount = [this](float amount, bool byDrag) {
        const juce::ScopedValueSetter<bool> guard(dragging_, byDrag);
        model_.setAmount(amount);
        sayFor(suggestAmountHint(), kAmountMs);
    };
    controls_.bar.onHear = [this](bool after) { model_.setAfter(after); };
    controls_.bar.onDismiss = [this] { model_.stop(); };
    controls_.bar.onApply = [this] { apply(); };
    model_.onChange = [this] { modelChanged(); };
    model_.onNote = [this](EQSuggestModel::Note note) {
        EqHint line;
        line.parts.push_back({{}, suggestNoteText(note)});
        juce::AccessibilityHandler::postAnnouncement(suggestNoteText(note),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
        sayFor(std::move(line), kNoteMs);
    };
    curve_.addListener(this);
    curve_.paintOverCurve = [this](juce::Graphics& g, float w, float h) {
        ghost_.paint(
            g, w, h, [this](float hz) { return usersDb(hz); }, synth::theme::themeOf(curve_).colors, curve_.dotScale());
        return ghost_.presence();
    };
    compare_.getLayer().moreDots = [this] {
        const auto plot = curve_.axisArea();
        auto centres = ghost_.dotCentres(plot.getWidth(), plot.getHeight(), [this](float hz) { return usersDb(hz); });
        for (auto& centre : centres)
            centre += plot.getPosition();
        return centres;
    };
    reportState();
    noteBlocked();
}

EQSuggest::~EQSuggest() {
    stopTimer();
    curve_.removeListener(this);
    curve_.paintOverCurve = nullptr;
    compare_.getLayer().moreDots = nullptr;
    model_.onChange = nullptr;
    model_.onNote = nullptr;
    controls_.release();
}

void EQSuggest::reportState() {
    synth::testmode::setStateProvider(controls_.button, [this](juce::DynamicObject& into) {
        constexpr const char* names[] = {"idle", "waiting", "listening", "showing"};
        into.setProperty("text", controls_.button.getButtonText());
        into.setProperty("state", names[(int)model_.state()]);
        into.setProperty("seconds", model_.heardSeconds());
        into.setProperty("bands", (int)model_.offersWithRoom().size());
        into.setProperty("suggested", suggestedBandsText(model_.offersWithRoom(), model_.amount()));
        into.setProperty("amount", juce::roundToInt(model_.amount() * 100.0f));
        into.setProperty("after", model_.isAfter());
        into.setProperty("canHear", model_.canHear());
        into.setProperty("preview", curve_.getModule().isPreviewShowing());
        into.setProperty("settled", ghost_.isSettled() && !controls_.barFade.isFading());
        into.setProperty("barShown", controls_.bar.isVisible());
        into.setProperty("hint", hint_.getHint().spoken());
        into.setProperty("blocked", model_.blockedBy().has_value());
    });
}

float EQSuggest::usersDb(float hz) const {
    return ParametricEQModule::responseDb(curve_.getBands(), curve_.getModule().getOutputGainDb(), hz);
}

void EQSuggest::press() {
    if (model_.isListening())
        model_.stop();
    else
        model_.start();
}

bool EQSuggest::escape() {
    if (model_.state() == State::Idle)
        return false;
    model_.stop();
    return true;
}

// One undo step for all of it. The dashed curve stands still over the curve it was drawn on, and leaves as the real
// bands arrive under it.
void EQSuggest::apply() {
    const auto bands = curve_.getBands();
    const float output = curve_.getModule().getOutputGainDb();
    if (model_.state() != State::Showing || model_.amount() <= 0.0f)
        return;
    if (curve_.onGestureStart)
        curve_.onGestureStart();
    const auto filled = model_.apply();
    if (curve_.onGestureEnd)
        curve_.onGestureEnd();
    static_cast<juce::Timer&>(curve_).timerCallback(); // read the new bands now, so the selection finds them on
    ghost_.land([bands, output](float hz) { return ParametricEQModule::responseDb(bands, output, hz); });
    if (!filled.empty())
        curve_.setSelection(filled, filled.front(), filled.front());
    if (controls_.bar.hasKeyboardFocus(true))
        curve_.grabKeyboardFocus(); // the next arrow already moves the new bands
    modelChanged();
}

void EQSuggest::eqCurveChanged() {
    model_.followFreeSlots();
    noteBlocked();
}

void EQSuggest::setScanning(bool scanning) {
    model_.setScanning(scanning);
    noteBlocked();
}

void EQSuggest::noteBlocked() {
    const auto why = model_.blockedBy();
    if (!controls_.button.setBlocked(why ? suggestNoteText(*why) : juce::String()))
        return;
    if (!why) { // the reason it gave no longer holds
        sayingMs_ = 0.0;
        rest();
    }
    run();
}

void EQSuggest::modelChanged() {
    const auto state = model_.state();
    const auto offers = model_.offersWithRoom();
    controls_.button.show(state, model_.heardSeconds());
    const bool arrived = state == State::Showing && shown_ != State::Showing;
    if (state == State::Showing) {
        std::vector<EQSuggestGhost::Band> bands;
        for (const auto& [band, slot] : model_.offers())
            bands.push_back({band, slot});
        ghost_.show(bands);
        ghost_.setAmount(model_.amount(), dragging_ || arrived);
        ghost_.setHeard(model_.isAfter());
        if (arrived)
            controls_.bar.setValues(model_.amount(), model_.isAfter());
    } else {
        ghost_.leave();
    }
    controls_.showBar(state == State::Showing);
    if (arrived) {
        juce::AccessibilityHandler::postAnnouncement("Suggested: " + suggestedBandsText(offers, model_.amount()),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
    }
    if (shown_ != state)
        sayingMs_ = 0.0;
    shown_ = state;
    rest();
    curve_.repaint();
    run();
}

EqHint EQSuggest::restingHint() const {
    if (model_.state() == State::Showing)
        return suggestShowingHint((int)model_.offersWithRoom().size(), model_.isAfter(), model_.canHear());
    if (!model_.isListening())
        return {};
    const auto play = compare_.getModel().isPlugin() ? juce::String()
                                                     : hint::formatKeyCapTextForPlatform(EQCurveComponent::bindingFor(
                                                           curve_.getShortcutManager(), "togglePlayback"));
    return suggestListeningHint(model_.state(), play);
}

void EQSuggest::rest() {
    if (sayingMs_ <= 0.0)
        hint_.say(restingHint());
}

void EQSuggest::sayFor(EqHint hint, double ms) {
    hint_.say(std::move(hint));
    sayingMs_ = ms;
    run();
}

void EQSuggest::run() {
    if (isTimerRunning())
        return;
    lastTickMs_ = juce::Time::getMillisecondCounterHiRes();
    startTimerHz(kTimerHz);
}

void EQSuggest::timerCallback() {
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit(0.0, 250.0, now - lastTickMs_);
    lastTickMs_ = now;
    step(dt);
}

void EQSuggest::step(double dtMs) {
    model_.step(dtMs * 0.001);
    if (model_.isListening())
        controls_.button.show(model_.state(), model_.heardSeconds());
    if (model_.state() == State::Showing && controls_.bar.setCanHear(model_.canHear()))
        rest();
    if (sayingMs_ > 0.0 && (sayingMs_ -= dtMs) <= 0.0)
        rest();

    const double film = dtMs / (double)motionFilmScale();
    const bool animate = movesFreely();
    const bool easing = controls_.button.step(film, animate);
    const bool drawn = ghost_.step(film, animate, animationsOff());
    if (drawn)
        curve_.repaint();
    if (!easing && !drawn && sayingMs_ <= 0.0 && model_.state() == State::Idle)
        stopTimer();
}

} // namespace synth::ui
