// DrumIdeasPanel: the controls of the Ideas popover and where they sit. DrumIdeasPanelView.cpp is what they do.

#include "DrumIdeasPanel.h"
#include "DrumIdeasSliderRow.h"

#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {

constexpr int kPad = 10;
constexpr int kGap = 6;
constexpr int kTitleHeight = 22;
constexpr int kRowHeight = 22;
constexpr int kLabelHeight = 16;
constexpr int kRowGap = 4;
constexpr int kDividerGap = 10;
constexpr int kSideHeight = 24;
constexpr int kHintHeight = 32; // two lines of the hint
constexpr int kActHeight = 24;
constexpr int kMakeWidth = 140;
constexpr int kTakeHeight = 48;
constexpr int kCaptionHeight = 16;
constexpr int kStarterColumns = 4;
constexpr float kSmallFont = 12.5f;
constexpr float kHeadingFont = 11.5f;

const char* const kSideNames[] = {"change", "randomize"};

void quiet(juce::Label& label) {
    label.setInterceptsMouseClicks(false, false);
    label.setWantsKeyboardFocus(false);
    label.setBorderSize({});
    label.setMinimumHorizontalScale(1.0f);
}

} // namespace

DrumIdeasPanel::DrumIdeasPanel(std::function<DrumIdeasContext()> context)
    : context_(std::move(context))
    , state_([this] { return nextSeed(); }) {
    setTitle("Ideas");
    setComponentID("drumIdeasPanel");
    setupLabels();
    setupIdeaButtons();
    setupSides();
    setupTakes();
    setupKeys();
    applyColours();
    setSize(kWidth, kHeight);
    refresh();
}

DrumIdeasPanel::~DrumIdeasPanel() {
    stopTimer();
    takesIn_.stop(vblank_);
    takesDim_.stop(vblank_);
    audition_.stop();
    notifyClosed();
}

// Children go in the order they read, top to bottom: Up/Down walk them in that order.
void DrumIdeasPanel::setupLabels() {
    for (auto* label : {&title_, &done_, &startersLabel_, &startersNote_, &fillsLabel_, &fillsNote_}) {
        quiet(*label);
        label->setFont(theme::AppLookAndFeel::uiFont(kSmallFont));
    }
    title_.setFont(theme::AppLookAndFeel::uiSemiBoldFont(13.0f));
    for (auto* label : {&startersLabel_, &fillsLabel_})
        label->setFont(theme::AppLookAndFeel::uiSemiBoldFont(kHeadingFont));
    for (auto* label : {&done_, &startersNote_, &fillsNote_})
        label->setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(title_);
    addChildComponent(done_);
    undo_.setComponentID("drumIdeasUndo");
    undo_.setTitle("Undo");
    undo_.setTooltip("Undo what just landed in the clip");
    undo_.onClick = [this] {
        if (onUndo)
            onUndo();
        refresh();
    };
    addChildComponent(undo_);
}

void DrumIdeasPanel::setupIdeaButtons() {
    addAndMakeVisible(startersLabel_);
    addAndMakeVisible(startersNote_);
    for (int i = 0; i < drumideas::kStyleCount; ++i) {
        const auto style = drumideas::styleAt(i);
        const auto name = drumideas::styleName(style);
        auto& button = starters_[(size_t)i];
        button = std::make_unique<DrumStarterChip>(name);
        button->setTooltip("Fill this clip with a " + name +
                           " pattern, repeated across the clip. The chosen style stays lit and the takes lean toward "
                           "it");
        button->onClick = [this, style] { pressStarter(style); };
        addAndMakeVisible(*button);
    }

    addAndMakeVisible(fillsLabel_);
    addAndMakeVisible(fillsNote_);
    for (const auto fill : {drumideas::Fill::SnareRoll, drumideas::Fill::TomFill}) {
        const bool roll = fill == drumideas::Fill::SnareRoll;
        auto& button = roll ? snareRoll_ : tomFill_;
        button.setTitle(drumideas::fillName(fill));
        button.setTooltip(juce::String("Replace the last ") + (roll ? "beat" : "two beats") +
                          " of the last bar (kicks stay) with " +
                          (roll ? "a rising snare roll" : "a tom fill, high to low") + ". One undo step");
        button.onClick = [this, fill] { pressFill(fill); };
        addAndMakeVisible(button);
    }
    everyFourth_.setTitle("Every 4th bar");
    everyFourth_.setTooltip("Fill bars 4, 8, 12 and so on instead of only the last bar (the last bar when the clip is "
                            "shorter than 4 bars)");
    setTogglePillStyle(everyFourth_, true);
    everyFourth_.onClick = [this] { updateView(); };
    addAndMakeVisible(everyFourth_);
}

void DrumIdeasPanel::setupSides() {
    sideSwitch_.setComponentID("drumIdeasSide");
    sideSwitch_.onChange = [this](int index) { chooseSide(static_cast<drumideas::Side>(index)); };
    addAndMakeVisible(sideSwitch_);

    sliderRows_[0] = std::make_unique<DrumIdeasSliderRow>(
        "Hits that change", "How many hits a take changes: Few is a light touch, Many changes a lot. Left and Right");
    sliderRows_[1] = std::make_unique<DrumIdeasSliderRow>(
        "Hits that play", "How many hits a new pattern has: Few is sparse, Many is busy. Left and Right");
    for (int i = 0; i < 2; ++i) {
        const auto side = static_cast<drumideas::Side>(i);
        auto& slider = sliderRows_[(size_t)i]->slider();
        slider.setComponentID(juce::String("drumIdeasHits-") + kSideNames[i]);
        slider.onValueChange = [this, side] { amountChanged(side); };
        slider.onDragStart = [this] { dragChanged(true); };
        slider.onDragEnd = [this] { dragChanged(false); };
        addChildComponent(*sliderRows_[(size_t)i]);
        rowFades_[(size_t)i] =
            std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{sliderRows_[(size_t)i].get()});
    }

    quiet(hint_);
    hint_.setFont(theme::AppLookAndFeel::uiFont(kSmallFont));
    hint_.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(hint_);
    quiet(lean_);
    lean_.setFont(theme::AppLookAndFeel::uiFont(kSmallFont));
    addChildComponent(lean_);
    keep_.setComponentID("drumIdeasKeep");
    keep_.setTitle("Keep kick and snare");
    keep_.setTooltip("Keep the kick and snare hits that are there, so a new pattern changes only the other drums");
    setTogglePillStyle(keep_, true);
    keep_.onClick = [this] {
        state_.setKeep(keep_.getToggleState());
        remakeTakes();
    };
    addChildComponent(keep_);
    make_.setComponentID("drumIdeasMake");
    make_.onClick = [this] { makeTakes(); };
    addAndMakeVisible(make_);

    doneFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&done_});
    undoFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&undo_});
    keepFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&keep_});
    leanFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&lean_});
}

void DrumIdeasPanel::setupTakes() {
    for (int i = 0; i < kTakes; ++i) {
        const auto number = juce::String(i + 1);
        takeGrids_[(size_t)i] = std::make_unique<DrumMiniGrid>();
        auto& grid = *takeGrids_[(size_t)i];
        grid.setComponentID("drumIdeasTake-" + number);
        grid.setTitle("Take " + number);
        grid.setEmptyText("Take " + number);
        grid.setTooltip("Play take " + number + " once. The clip stays as it is");
        grid.onClick = [this, i] { playTake(i); };
        addAndMakeVisible(grid);
    }
    for (int i = 0; i < kTakes; ++i) {
        const auto number = juce::String(i + 1);
        auto& caption = captions_[(size_t)i];
        quiet(caption);
        caption.setFont(theme::AppLookAndFeel::uiFont(kSmallFont));
        caption.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(caption);
        uses_[(size_t)i] = std::make_unique<SpaceClaimingButton<juce::TextButton>>("Use this");
        auto& use = *uses_[(size_t)i];
        use.setComponentID("drumIdeasUse-" + number);
        use.setToggleable(true);
        use.onClick = [this, i] { useTake(i); };
        addAndMakeVisible(use);
    }
    audition_.onHit = [this](int pitch, int velocity) {
        if (onAudition)
            onAudition(pitch, velocity);
    };
    audition_.onProgress = [this](float fraction) {
        if (playingTake_ >= 0)
            takeGrids_[(size_t)playingTake_]->setPlayhead(fraction);
    };
    audition_.onFinished = [this] {
        if (playingTake_ >= 0)
            takeGrids_[(size_t)playingTake_]->setPlaying(false);
        playingTake_ = -1;
    };
}

void DrumIdeasPanel::setupKeys() {
    keys_ = std::make_unique<DrumIdeasKeys>(*this);
    std::vector<juce::Component*> controls{&undo_,
                                           &snareRoll_,
                                           &tomFill_,
                                           &everyFourth_,
                                           &sideSwitch_,
                                           &sliderRows_[0]->slider(),
                                           &sliderRows_[1]->slider(),
                                           &keep_,
                                           &make_};
    for (auto& chip : starters_)
        controls.push_back(chip.get());
    for (int i = 0; i < kTakes; ++i) {
        controls.push_back(takeGrids_[(size_t)i].get());
        controls.push_back(uses_[(size_t)i].get());
    }
    for (auto* control : controls)
        control->addKeyListener(keys_.get());
}

void DrumIdeasPanel::applyColours() {
    const auto& c = theme::themeOf(*this).colors;
    for (auto* label : {&title_, &startersLabel_, &fillsLabel_})
        label->setColour(juce::Label::textColourId, c.textPrimary);
    for (auto* label : {&done_, &startersNote_, &fillsNote_, &hint_, &lean_})
        label->setColour(juce::Label::textColourId, c.textMuted);
    for (auto& caption : captions_)
        caption.setColour(juce::Label::textColourId, c.textMuted);
    make_.setColour(juce::TextButton::buttonColourId, c.accent);
    make_.setColour(juce::TextButton::textColourOffId, c.bg0);
    for (auto& use : uses_) {
        use->setColour(juce::TextButton::buttonOnColourId,
                       use->findColour(juce::TextButton::buttonColourId).overlaidWith(c.accent.withAlpha(0.3f)));
        use->setColour(juce::TextButton::textColourOnId, c.textPrimary);
    }
}

void DrumIdeasPanel::lookAndFeelChanged() { applyColours(); }

void DrumIdeasPanel::paint(juce::Graphics& g) {
    const auto& c = theme::themeOf(*this).colors;
    theme::fillPopoverContent(g, *this);
    g.setColour(c.border);
    for (const int y : dividerY_)
        if (y > 0)
            g.drawHorizontalLine(y, static_cast<float>(kPad), static_cast<float>(getWidth() - kPad));
}

void DrumIdeasPanel::resized() {
    auto area = getLocalBounds().reduced(kPad);
    layoutHeader(area);
    layoutSides(area);
    layoutTakes(area);
}

// "Ideas", and at the right what just landed with its Undo button.
void DrumIdeasPanel::layoutDone() {
    auto row = getLocalBounds().reduced(kPad).removeFromTop(kTitleHeight);
    row.removeFromLeft(60);
    const int width = theme::AppLookAndFeel::uiTextWidth(undo_.getButtonText(), 13.0f) + 24;
    undo_.setBounds(row.removeFromRight(width));
    row.removeFromRight(kGap);
    done_.setBounds(row);
}

void DrumIdeasPanel::layoutHeader(juce::Rectangle<int>& area) {
    title_.setBounds(area.removeFromTop(kTitleHeight).removeFromLeft(60));
    layoutDone();
    area.removeFromTop(kRowGap);

    const auto heading = [&area](juce::Label& label, juce::Label& note) {
        auto row = area.removeFromTop(kLabelHeight);
        label.setBounds(row.removeFromLeft(
            juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(label.getFont(), label.getText()))) + 4));
        note.setBounds(row);
    };
    heading(startersLabel_, startersNote_);
    const int buttonWidth = (area.getWidth() - (kStarterColumns - 1) * kGap) / kStarterColumns;
    for (int row = 0; row < drumideas::kStyleCount / kStarterColumns; ++row) {
        if (row > 0)
            area.removeFromTop(kRowGap);
        auto strip = area.removeFromTop(kRowHeight);
        for (int col = 0; col < kStarterColumns; ++col) {
            starters_[(size_t)(row * kStarterColumns + col)]->setBounds(strip.removeFromLeft(buttonWidth));
            strip.removeFromLeft(kGap);
        }
    }
    dividerY_[0] = area.removeFromTop(kDividerGap).getCentreY();

    heading(fillsLabel_, fillsNote_);
    auto fillsRow = area.removeFromTop(kRowHeight);
    snareRoll_.setBounds(fillsRow.removeFromLeft(buttonWidth));
    fillsRow.removeFromLeft(kGap);
    tomFill_.setBounds(fillsRow.removeFromLeft(buttonWidth));
    fillsRow.removeFromLeft(kGap);
    everyFourth_.setBounds(
        fillsRow.removeFromLeft(theme::AppLookAndFeel::togglePillWidth(everyFourth_.getButtonText())));
    dividerY_[1] = area.removeFromTop(kDividerGap).getCentreY();
}

// Both sides are laid out in the same places, so switching moves nothing.
void DrumIdeasPanel::layoutSides(juce::Rectangle<int>& area) {
    sideSwitch_.setBounds(area.removeFromTop(kSideHeight));
    area.removeFromTop(kGap);
    const auto rows = area.removeFromTop(DrumIdeasSliderRow::kHeight);
    for (auto& row : sliderRows_)
        row->setBounds(rows);
    hint_.setBounds(area.removeFromTop(kHintHeight));
    area.removeFromTop(2);
    auto act = area.removeFromTop(kActHeight);
    make_.setBounds(act.removeFromRight(kMakeWidth));
    act.removeFromRight(kGap);
    lean_.setBounds(act);
    keep_.setBounds(act.removeFromLeft(theme::AppLookAndFeel::togglePillWidth(keep_.getButtonText())));
    area.removeFromTop(kGap);
}

void DrumIdeasPanel::layoutTakes(juce::Rectangle<int>& area) {
    auto takes = area.removeFromTop(kTakeHeight);
    auto captions = area.removeFromTop(kCaptionHeight);
    auto uses = area.removeFromTop(kRowHeight);
    const int width = (area.getWidth() - (kTakes - 1) * kGap) / kTakes;
    for (int i = 0; i < kTakes; ++i) {
        takeGrids_[(size_t)i]->setBounds(takes.removeFromLeft(width));
        captions_[(size_t)i].setBounds(captions.removeFromLeft(width));
        uses_[(size_t)i]->setBounds(uses.removeFromLeft(width));
        takes.removeFromLeft(kGap);
        captions.removeFromLeft(kGap);
        uses.removeFromLeft(kGap);
    }
}

void DrumIdeasPanel::notifyClosed() {
    if (closedNotified_)
        return;
    closedNotified_ = true;
    if (onClosed)
        onClosed();
}

// Escape: the box fades out; the owner gets the focus back at once.
void DrumIdeasPanel::onPopoverCancel() {
    audition_.stop();
    notifyClosed();
}

} // namespace synth::ui
