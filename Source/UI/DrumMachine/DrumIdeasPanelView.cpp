// DrumIdeasPanelView: what the Ideas popover does: follows the clip, lands starters, fills and takes, counts, plays a
// take and moves between its two sides.

#include "DrumIdeasPanel.h"
#include "DrumIdeasSliderRow.h"

#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"

namespace synth::ui {

namespace {

constexpr double kFadeInMs = 160.0;
constexpr double kFadeReducedMs = 80.0;
constexpr float kDimmed = 0.4f;
constexpr float kFadeFrom = 0.15f;
constexpr double kCountSliceMs = 4.0;
constexpr int kCountTickMs = 15;

/** The side the next panel opens on; an empty clip overrules it without changing it. */
drumideas::Side& rememberedSide() {
    static drumideas::Side side = drumideas::Side::Change;
    return side;
}

std::optional<drumideas::Style> styleOf(int index) {
    if (index < 0 || index >= drumideas::kStyleCount)
        return std::nullopt;
    return drumideas::styleAt(index);
}

size_t sideIndex(drumideas::Side side) { return static_cast<size_t>(side); }

} // namespace

void DrumIdeasPanel::forgetSideForTest() { rememberedSide() = drumideas::Side::Change; }

int DrumIdeasPanel::nextSeed() {
    if (seeded_)
        return seed_++;
    return static_cast<int>(juce::Time::currentTimeMillis() & 0x7fffffff) ^ (seed_++ * 7919);
}

juce::Slider& DrumIdeasPanel::getSlider(drumideas::Side side) noexcept {
    return sliderRows_[sideIndex(side)]->slider();
}
juce::Slider& DrumIdeasPanel::getAmountSlider() noexcept { return getSlider(side_); }
juce::String DrumIdeasPanel::getCountText() const { return sliderRows_[sideIndex(side_)]->countText(); }

void DrumIdeasPanel::setSelectedStyle(int style) {
    selectedStyle_ = styleOf(style).has_value() ? style : -1;
    state_.setStyle(styleOf(selectedStyle_));
    for (int i = 0; i < drumideas::kStyleCount; ++i)
        starters_[(size_t)i]->setSelected(i == selectedStyle_);
}

//==============================================================================
void DrumIdeasPanel::refresh() {
    if (busy_)
        return;
    seen_ = context_ ? context_() : DrumIdeasContext{};
    setSelectedStyle(seen_.drumStyle);
    state_.sync(seen_.notes, seen_.grid);
    if (!opened_) {
        opened_ = true;
        side_ = seen_.notes.empty() ? drumideas::Side::Randomize : rememberedSide();
        for (int i = 0; i < 2; ++i)
            rowFades_[(size_t)i]->snapTo(i == static_cast<int>(sideIndex(side_)));
        keepFade_->snapTo(side_ == drumideas::Side::Randomize);
        leanFade_->snapTo(side_ == drumideas::Side::Change);
        sideSwitch_.setSelectedIndex(static_cast<int>(sideIndex(side_)), juce::dontSendNotification);
    } else if (seen_.notes.empty() && side_ == drumideas::Side::Change) {
        showSide(drumideas::Side::Randomize);
    }
    updateView();
}

void DrumIdeasPanel::showSide(drumideas::Side side) {
    if (side == side_)
        return;
    audition_.stop();
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused != nullptr && (focused == &keep_ || focused == &getSlider(side_)))
        keepFocusAlive(*focused);
    side_ = side;
    sideSwitch_.setSelectedIndex(static_cast<int>(sideIndex(side)), juce::dontSendNotification);
    for (int i = 0; i < 2; ++i)
        rowFades_[(size_t)i]->setShown(i == static_cast<int>(sideIndex(side)));
    keepFade_->setShown(side == drumideas::Side::Randomize);
    leanFade_->setShown(side == drumideas::Side::Change);
    fadeTakesIn();
}

void DrumIdeasPanel::chooseSide(drumideas::Side side) {
    rememberedSide() = side;
    showSide(side);
    updateView();
}

/** `leaving` is about to hide or grey: its focus goes to the side switch, which is always live. */
void DrumIdeasPanel::keepFocusAlive(juce::Component& leaving) {
    if (leaving.hasKeyboardFocus(true))
        sideSwitch_.grabKeyboardFocus();
}

void DrumIdeasPanel::updateView() {
    const bool empty = seen_.notes.empty();
    const bool change = side_ == drumideas::Side::Change;
    sideSwitch_.setSegmentEnabled(0, !empty);
    sideSwitch_.setTooltip(empty ? "This clip is empty, so there is nothing to change yet"
                                 : "Change this pattern, or write a new one. Left and Right");

    const int bars = drumideas::fillBars(seen_.grid, false).front() + 1;
    fillsNote_.setText(everyFourth_.getToggleState() && bars >= 4
                           ? "replaces the end of bars 4, 8, 12 and so on, kicks stay"
                           : "replaces the end of the last bar, kicks stay",
                       juce::dontSendNotification);

    juce::String hint;
    if (empty)
        hint = "This clip is empty, so there is nothing to change yet.";
    else if (!change)
        hint = "Writes a new pattern. The style above is not used.";
    else if (state_.amount(side_) >= 95)
        hint = "Adds, moves or removes hits, the main kick and snare too.";
    else
        hint = "Adds, moves or removes hits. The main kick and snare stay.";
    hint_.setText(hint, juce::dontSendNotification);
    lean_.setText(selectedStyle_ >= 0 ? "Leans toward " + drumideas::styleName(drumideas::styleAt(selectedStyle_))
                                      : juce::String("No style picked"),
                  juce::dontSendNotification);

    if (empty)
        keepFocusAlive(keep_);
    keep_.setToggleState(state_.keepsKickAndSnare(), juce::dontSendNotification);
    keep_.setEnabled(!empty);

    updateTakes();
    updateCounts();
    updateDone();
}

void DrumIdeasPanel::updateTakes() {
    const bool change = side_ == drumideas::Side::Change;
    const auto& takes = state_.takes(side_);
    const bool made = !takes.empty();
    make_.setButtonText(made ? "Make 3 more takes" : "Make 3 takes");
    make_.setTitle(make_.getButtonText());
    make_.setTooltip(change ? "Make three variations of this clip to hear and pick from. The clip stays as it is"
                            : "Write three new patterns to hear and pick from. The clip stays as it is");
    for (int i = 0; i < kTakes; ++i) {
        const auto number = juce::String(i + 1);
        auto& grid = *takeGrids_[(size_t)i];
        auto notes = made ? takes[(size_t)i] : std::vector<synth::MidiNote>{};
        if (playingTake_ == i && !drumideas::samePattern(notes, grid.getNotes()))
            audition_.stop();
        juce::String caption;
        if (made && change) {
            const auto diff = drumideas::diffHits(state_.base(side_), notes, seen_.grid.cellGrid());
            caption = diff.added + diff.gone == 0
                          ? juce::String("same hits, new loudness")
                          : juce::String(diff.added) + " new, " + juce::String(diff.gone) + " gone";
        } else if (made) {
            caption = juce::String(static_cast<int>(notes.size())) + " hits";
        }
        captions_[(size_t)i].setText(caption, juce::dontSendNotification);
        grid.setNotes(std::move(notes), seen_.grid);

        auto& use = *uses_[(size_t)i];
        const bool used = state_.used(side_) == i;
        if (!made)
            keepFocusAlive(use);
        use.setEnabled(made);
        use.setButtonText(used ? "In your clip" : "Use this");
        use.setTitle(used ? "Take " + number + " is in your clip" : "Use take " + number);
        use.setTooltip(used ? "Take " + number + " is in your clip"
                            : "Use take " + number +
                                  ": it replaces the pattern, playback keeps going, and one undo brings the old "
                                  "pattern back");
        use.setToggleState(used, juce::dontSendNotification);
    }
}

void DrumIdeasPanel::updateDone() {
    const bool shown = landed_.isNotEmpty() && landedStep_ != 0 && seen_.undoStep == landedStep_;
    undo_.setButtonText(seen_.undoShortcut.isEmpty() ? juce::String("Undo") : "Undo  " + seen_.undoShortcut);
    layoutDone();
    if (!shown)
        keepFocusAlive(undo_);
    const bool newWords = shown && done_.getText() != landed_;
    if (shown)
        done_.setText(landed_, juce::dontSendNotification);
    if (newWords)
        doneFade_->snapTo(false);
    doneFade_->setShown(shown);
    undoFade_->setShown(shown);
}

//==============================================================================
void DrumIdeasPanel::updateCounts() {
    const auto& randomBase = state_.base(drumideas::Side::Randomize);
    sliderRows_[1]->setCount(drumideas::expectedHits(
        randomBase, seen_.grid, state_.amount(drumideas::Side::Randomize) / 100.0, state_.keepsKickAndSnare()));
    counter_.reset(state_.base(drumideas::Side::Change), seen_.grid, styleOf(selectedStyle_));
    advanceCounts(kCountSliceMs);
}

// A take per step, so a long busy clip is counted over several ticks while the old number stays.
void DrumIdeasPanel::advanceCounts(double budgetMs) {
    const double amount = state_.amount(drumideas::Side::Change) / 100.0;
    const double until = juce::Time::getMillisecondCounterHiRes() + budgetMs;
    while (!counter_.ready(amount) && juce::Time::getMillisecondCounterHiRes() < until)
        counter_.advance();
    if (counter_.ready(amount)) {
        stopTimer();
        sliderRows_[0]->setCount(counter_.at(amount));
    } else {
        if (sliderRows_[0]->countText().isEmpty()) // nothing to keep showing on the first count
            sliderRows_[0]->setCount(counter_.rough(amount));
        if (!isTimerRunning())
            startTimer(kCountTickMs);
    }
}

void DrumIdeasPanel::timerCallback() { advanceCounts(kCountSliceMs); }

void DrumIdeasPanel::finishCountsForTest() {
    const double amount = state_.amount(drumideas::Side::Change) / 100.0;
    while (!counter_.ready(amount))
        counter_.advance();
    advanceCounts(0.0);
}

//==============================================================================
// The owner's edit refreshes the panel while it is half done, so those refreshes wait for the end.
void DrumIdeasPanel::runAction(const juce::String& landed, const std::function<void()>& action) {
    const int before = context_ ? context_().undoStep : 0;
    busy_ = true;
    action();
    busy_ = false;
    const int after = context_ ? context_().undoStep : 0;
    if (after != before) {
        landed_ = landed;
        landedStep_ = after;
    }
    refresh();
}

void DrumIdeasPanel::pressStarter(drumideas::Style style) {
    setSelectedStyle(static_cast<int>(style));
    runAction("Filled with " + drumideas::styleName(style), [this, style] {
        if (onStarter)
            onStarter(style);
    });
}

void DrumIdeasPanel::pressFill(drumideas::Fill fill) {
    runAction(drumideas::fillName(fill) + " added", [this, fill] {
        if (onFill)
            onFill(fill, everyFourth_.getToggleState());
    });
}

void DrumIdeasPanel::useTake(int index) {
    const auto& takes = state_.takes(side_);
    if (takes.empty() || state_.used(side_) == index)
        return;
    const auto notes = takes[(size_t)index];
    runAction("Take " + juce::String(index + 1) + " is in your clip", [this, &notes, index] {
        if (onPick)
            onPick(notes, index);
    });
}

void DrumIdeasPanel::makeTakes() {
    audition_.stop();
    state_.make(side_);
    madeAmount_[sideIndex(side_)] = state_.amount(side_);
    updateView();
    fadeTakesIn();
}

void DrumIdeasPanel::remakeTakes() {
    if (state_.remake(side_)) {
        madeAmount_[sideIndex(side_)] = state_.amount(side_);
        updateView();
        fadeTakesIn();
    } else {
        updateView();
    }
}

void DrumIdeasPanel::amountChanged(drumideas::Side side) {
    state_.setAmount(side, juce::roundToInt(getSlider(side).getValue()));
    // Keys and the wheel may end no drag, so the takes follow the value itself when nothing is being dragged.
    if (!dragging_ && side == side_ && madeAmount_[sideIndex(side)] != state_.amount(side))
        remakeTakes();
    else
        updateView();
}

void DrumIdeasPanel::dragChanged(bool dragging) {
    dragging_ = dragging;
    easeTakeDim(dragging && !state_.takes(side_).empty());
    if (!dragging && madeAmount_[sideIndex(side_)] != state_.amount(side_))
        remakeTakes();
}

// Plays the take once, in time; pressing it again (or another take) stops the pass.
void DrumIdeasPanel::playTake(int index) {
    const bool same = playingTake_ == index && audition_.isPlaying();
    audition_.stop();
    const auto& takes = state_.takes(side_);
    if (same || takes.empty() || takes[(size_t)index].empty())
        return;
    playingTake_ = index;
    takeGrids_[(size_t)index]->setPlaying(true);
    audition_.start(takes[(size_t)index], seen_.grid.lengthBeats, seen_.secondsPerBeat);
}

//==============================================================================
void DrumIdeasPanel::applyTakeAlpha() {
    for (int i = 0; i < kTakes; ++i) {
        takeGrids_[(size_t)i]->setAlpha(inAlpha_ * dimAlpha_);
        captions_[(size_t)i].setAlpha(inAlpha_ * dimAlpha_);
    }
}

void DrumIdeasPanel::fadeTakesIn() {
    takesIn_.stop(vblank_);
    inAlpha_ = 1.0f;
    if (FadeVisibility::canAnimateIn(this)) {
        inAlpha_ = kFadeFrom;
        takesIn_.start(
            vblank_, motionMs(kFadeInMs, kFadeReducedMs), [](float t) { return t; },
            [this](float t) {
                inAlpha_ = kFadeFrom + (1.0f - kFadeFrom) * t;
                applyTakeAlpha();
            },
            [this] {
                inAlpha_ = 1.0f;
                applyTakeAlpha();
            });
    }
    applyTakeAlpha();
}

void DrumIdeasPanel::easeTakeDim(bool dim) {
    takesDim_.stop(vblank_);
    const float from = dimAlpha_;
    const float to = dim ? kDimmed : 1.0f;
    if (!FadeVisibility::canAnimateIn(this)) {
        dimAlpha_ = to;
        applyTakeAlpha();
        return;
    }
    takesDim_.start(
        vblank_, motionMs(kFadeInMs, kFadeReducedMs), [](float t) { return t; },
        [this, from, to](float t) {
            dimAlpha_ = from + (to - from) * t;
            applyTakeAlpha();
        },
        [this, to] {
            dimAlpha_ = to;
            applyTakeAlpha();
        });
}

} // namespace synth::ui
