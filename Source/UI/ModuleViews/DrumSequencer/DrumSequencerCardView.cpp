// DrumSequencerCardView.cpp -- the controls round the grid: building them, where they stand, what they say, and the
// card's height. The pattern itself (the scratch document, the undo record, the playback) is in
// DrumSequencerCardPattern.cpp.
#include "DrumSequencerCardView.h"
#include "Modules/CardViewState.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/DrumMachine/DrumToolbarCaption.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/HearNotes.h"
#include "UI/Layout/LaneChips/LaneChipRow.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/ModuleViews/StepGrid/StepGridPageStrip.h"
#include "UI/ModuleViews/StepGrid/StepGridTools.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <utility>

namespace synth::ui {

namespace {
constexpr int kPad = DrumMachineComponent::kBottomPad;
constexpr int kToolsTop = 2;
constexpr int kToolRow = 24;
constexpr int kRowGap = 4;
constexpr int kStripHeight = 18;
constexpr int kGap = 4;
constexpr int kGroupGap = 10;
constexpr int kFieldHeight = 20;
constexpr const char* kMoveCaption = "Move";
constexpr const char* kPatternCaption = "Pattern";
constexpr const char* kStepsCaption = "Steps";
constexpr const char* kDensityCaption = "Drum density";
constexpr const char* kChanceCaption = "Drum chance";
constexpr const char* kStarterHint = "Click a step, or press Ideas for a starter";
constexpr const char* kNoKitHint = "Cable Midi Out to a Drum Kit";
constexpr const char* kNothingToMove = "Add a hit first";

int captionWidth(const juce::Component& owner, const char* text) {
    return drumtoolbar::captionWidth(theme::themeOf(owner), text);
}
} // namespace

DrumSequencerCardView::DrumSequencerCardView(DrumSequencerModule& module)
    : module_(module)
    , grid_(std::make_unique<DrumMachineComponent>())
    , pages_(std::make_unique<StepGridPageStrip>())
    , marks_(*this)
    , frames_(std::make_unique<MotionFramePump>(*this)) {
    setTitle("Drum pattern card");
    addAndMakeVisible(*grid_);
    setupTools();
    setupDrumFields();
    setupHost();
    refreshAll();
    hint_.repaintArea = [this] { return hintBounds_; };
    hint_.onSettled = [this] {
        if (hint_.value() > 0.0f)
            return;
        hintShown_ = hintWanted_;
        hint_.setShown(hintShown_.isNotEmpty());
    };
    hint_.snapTo(hintShown_.isNotEmpty());
}

DrumSequencerCardView::~DrumSequencerCardView() = default;

void DrumSequencerCardView::setupTools() {
    randomize_ = StepGridTools::makeButton(StepGridTools::Tool::Randomize);
    randomize_->setTitle("Randomize the pattern");
    randomize_->setTooltip("Randomize: write a new pattern in this slot. Undo brings the old one back");
    randomize_->onClick = [this] { grid_->randomizePattern(juce::Random::getSystemRandom().nextInt()); };
    left_ = StepGridTools::makeButton(StepGridTools::Tool::ShiftLeft);
    left_->onClick = [this] { grid_->shiftPattern(-1); };
    right_ = StepGridTools::makeButton(StepGridTools::Tool::ShiftRight);
    right_->onClick = [this] { grid_->shiftPattern(1); };
    putInSong_ = StepGridTools::makeButton(StepGridTools::Tool::PutInSong);
    putInSong_->onClick = [this] {
        if (hooks_.putInSong)
            hooks_.putInSong(*putInSong_);
    };

    steps_ = std::make_unique<CardStepper>(kStepsCaption);
    steps_->setTitle("Steps in the pattern");
    steps_->setTooltip("Steps: how long the pattern is, 1 to 256. Hits past a shorter end are kept");
    steps_->setRange(1, kMaxDrumSequencerSteps, 16);
    steps_->setWidestValueText("256");
    steps_->setTypable(true);
    steps_->onStep = [this](int) { steps_->setValueText(juce::String(steps_->getValue())); };
    steps_->onGestureBegin = [this] { stepsHeld_ = true; };
    steps_->onGestureEnd = [this] {
        if (moduleGone())
            return;
        if (std::exchange(stepsHeld_, false)) // not when another pattern came up under the drag
            grid_->setPatternSteps(steps_->getValue());
        refreshSteps();
    };
    steps_->onTypedValue = [this](const juce::String& text) {
        if (text.containsAnyOf("0123456789"))
            grid_->setPatternSteps(juce::jlimit(1, kMaxDrumSequencerSteps, text.getIntValue()));
        refreshSteps();
    };

    patterns_.onPick = [this](int slot) { pickPattern(slot); };
    pages_->onViewPage = [this](int page) {
        followsPages_ = false; // looking at a page of one's own: playback no longer turns it
        grid_->showPage(page);
        refreshPages();
    };
    pages_->onFollow = [this](bool follow) {
        followsPages_ = follow;
        refreshPages();
    };
    for (juce::Component* part :
         {static_cast<juce::Component*>(randomize_.get()), static_cast<juce::Component*>(left_.get()),
          static_cast<juce::Component*>(right_.get()), static_cast<juce::Component*>(steps_.get()),
          static_cast<juce::Component*>(putInSong_.get()), static_cast<juce::Component*>(&patterns_)})
        addAndMakeVisible(part);
    addChildComponent(*pages_);
}

void DrumSequencerCardView::setupDrumFields() {
    density_ = std::make_unique<CardStepper>(kDensityCaption);
    density_->setTooltip("Density of the picked drum: 50% is as drawn, less drops weak hits, more adds hits");
    chance_ = std::make_unique<CardStepper>(kChanceCaption);
    chance_->setTooltip("Chance of the picked drum: how often its hits sound, on top of each hit's own");
    setupAmount(*density_, true);
    setupAmount(*chance_, false);
    addAndMakeVisible(*density_);
    addAndMakeVisible(*chance_);
}

// The grid is bound to the scratch document last: its first open lays rows out, and it asks the host while it does.
void DrumSequencerCardView::setupHost() {
    host_.record = [this](const std::function<void()>& edit) { recordEdit(edit); };
    host_.reload = [this] { reloadFromModule(); };
    host_.heightMoved = [this](DrumHeightStage stage) { onHeightMoved(stage); };
    host_.changed = [this] { refreshAll(); };
    host_.pageTurnedByKeys = [this] { followsPages_ = false; }; // else playback turns the page back under the keys
    host_.hitShare = [this](int pitch, int step) { return marks_.hitShare(pitch, step); };
    host_.addedHits = [this]() -> const std::vector<DrumPatternHost::AddedHit>& { return marks_.addedHits(); };
    marks_.repaintCell = [this](DrumPassMarks::Cell cell) { grid_->repaintStep(cell.first, cell.second); };
    frames_->onFrame = [this] { return followFrame(); };
    grid_->setPatternHost(&host_);
    grid_->kitRowsProvider = [this](KitRows& rows) { return hooks_.kitRows && hooks_.kitRows(rows); };
    grid_->onToggleShowAllKitPads = [this] {
        if (hooks_.toggleShowAllPads)
            hooks_.toggleShowAllPads();
    };
    grid_->onSetKitPadsShown = [this](const std::vector<int>& pads, bool shown) {
        if (hooks_.setPadsShown)
            hooks_.setPadsShown(pads, shown);
    };
    grid_->onAuditionNote = [this](int pitch, float velocity01, bool on) {
        if (hooks_.audition)
            hooks_.audition(pitch, velocity01, on);
    };

    const auto track = scratch_.addTrack(TrackKind::Midi, "Pattern");
    scratchId_ = scratch_.addClip(track, 0.0, kDrumSequencerBeatsPerBar, "Pattern");
    scratchShell_ = scratch_.toVar();
    shown_ = pickedPattern();
    loadScratch();
    seenGeneration_ = module_.patternGeneration();
    grid_->setTimelineDoc(&scratch_);
    grid_->openClip(scratchId_);
    if (const auto lanes = module_.getCardViewState().drumLanes)
        for (int i = 0; i < kDrumLaneKindCount; ++i)
            grid_->setLaneShown(static_cast<DrumLaneKind>(i), (*lanes & (1 << i)) != 0);
    refreshMarks(true);
}

// The undo manager comes with the card's hooks, after the grid opened: opening it again takes the history as it is now,
// so an undo from before the card existed is not read as one to follow.
void DrumSequencerCardView::setHooks(DrumSequencerCardHooks hooks) {
    hooks_ = std::move(hooks);
    hooksSet_ = true;
    grid_->setUndoManager(hooks_.undoManager);
    grid_->getHearNotes().setSettings(hooks_.settings);
    StepGridTools::setDragPayload(*putInSong_, hooks_.songDragPayload);
    grid_->openClip(scratchId_);
    seenRestore_ = 0;
    syncPattern();
    refreshAll();
}

//==============================================================================
// Without a kit: the card's cable is not part of the module, so a static measure cannot know the kit's rows; the live
// card measures itself again on its first tick.
int DrumSequencerCardView::preferredHeightFor(DrumSequencerModule& module) {
    const int picked = [&module] {
        const auto* param =
            dynamic_cast<juce::AudioParameterInt*>(findParameterByID(&module, drum_sequencer_ids::kPattern));
        return param != nullptr ? juce::jlimit(0, kDrumSequencerPatterns - 1, param->get() - 1) : 0;
    }();
    const int rows = static_cast<int>(visibleDrumLanes(&module.getPattern(picked).clip, false).size());
    int lanes = 0;
    if (const auto shown = module.getCardViewState().drumLanes)
        for (int i = 0; i < kDrumLaneKindCount; ++i)
            lanes += (*shown >> i) & 1;
    return DrumMachineComponent::patternHeaderHeight() + rows * DrumMachineComponent::kRowHeight +
           lanes * DrumMachineComponent::kLaneHeight + LaneChipRow::kHeight + 2 * kPad + kDrumHostFieldsRow;
}

int DrumSequencerCardView::currentLayoutHeight() const { return grid_->patternHeight(settling_); }

std::uint8_t DrumSequencerCardView::lanesMask() const {
    int mask = 0;
    for (int i = 0; i < kDrumLaneKindCount; ++i)
        if (grid_->isLaneShown(static_cast<DrumLaneKind>(i)))
            mask |= 1 << i;
    return static_cast<std::uint8_t>(mask);
}

// Whether the change is one the person just asked for here (a lane chip, Show all), which also remembers the lanes.
bool DrumSequencerCardView::takeUserResize() {
    bool asked = false;
    auto state = module_.getCardViewState();
    if (const auto mask = lanesMask(); mask != state.drumLanes.value_or(0)) {
        state.drumLanes = mask == 0 ? std::nullopt : std::optional<std::uint8_t>(mask);
        module_.setCardViewState(state);
        asked = true;
    }
    if (grid_->isShowAllDrums() != seenShowAll_) {
        seenShowAll_ = grid_->isShowAllDrums();
        asked = true;
    }
    return asked;
}

// The card follows every frame of a lane or row folding. The neighbours move only for a change the person asked for on
// this card, once: before a card that grows (at the height it will have), after one that shrinks. A row that comes
// with a cable, a load or an undo never moves them, because that would be outside its undo step.
void DrumSequencerCardView::onHeightMoved(DrumHeightStage stage) {
    if (takeUserResize())
        roomOwed_ = true;
    const auto relayout = [this] {
        if (hooks_.layoutChanged && currentLayoutHeight() != getHeight())
            hooks_.layoutChanged();
    };
    const bool grows = grid_->patternHeight(true) > getHeight();
    if (roomOwed_ && grows && stage != DrumHeightStage::moving) {
        roomOwed_ = false;
        settling_ = true;
        relayout();
        if (hooks_.makeRoom)
            hooks_.makeRoom();
        settling_ = false;
    }
    relayout();
    if (roomOwed_ && stage == DrumHeightStage::landed) {
        roomOwed_ = false;
        if (hooks_.makeRoom)
            hooks_.makeRoom();
    }
}

void DrumSequencerCardView::takeKitNow(bool animate) {
    if (animate) {
        roomOwed_ = true;
        grid_->refreshKitRows();
        roomOwed_ = false; // fewer rows: the neighbours stay where they are
    } else {
        const int before = currentLayoutHeight();
        grid_->openClip(scratchId_);
        if (hooks_.makeRoom && currentLayoutHeight() > before)
            hooks_.makeRoom();
    }
    refreshHint();
    refreshDrumFields();
}

//==============================================================================
void DrumSequencerCardView::refreshAll() {
    refreshTools();
    refreshDrumFields();
    refreshSteps();
    refreshPages();
    refreshHint();
}

// An arrow with nothing to move and a copy with nothing to copy say why, and hand the keyboard to the grid rather than
// losing it.
void DrumSequencerCardView::refreshTools() {
    const bool canMove = !scratchClip().notes.empty();
    using Tool = StepGridTools::Tool;
    for (auto [button, tool] : {std::pair{left_.get(), Tool::ShiftLeft}, std::pair{right_.get(), Tool::ShiftRight},
                                std::pair{putInSong_.get(), Tool::PutInSong}}) {
        if (canMove_ == canMove)
            break;
        if (!canMove && button->hasKeyboardFocus(true))
            grid_->grabKeyboardFocus();
        button->setEnabled(canMove);
        button->setTooltip(canMove ? StepGridTools::tooltipFor(tool) : juce::String(kNothingToMove));
    }
    canMove_ = canMove;
    const auto playback = module_.getPlayback();
    patterns_.setState(shown_, playback.playing ? playback.pattern : -1, filledMask());
}

void DrumSequencerCardView::refreshDrumFields() {
    const int pitch = grid_->getSelectedPitch();
    const auto amounts = module_.getPattern(shown_).amountsFor(pitch);
    const auto name = drumLaneFor(grid_->kitRows(), pitch).name;
    const auto show = [&name](CardStepper& field, float amount, const char* what) {
        const int percent = juce::roundToInt(amount * 100.0f);
        field.setValue(percent);
        const auto text = juce::String(percent) + "%";
        if (field.getValueText() != text)
            field.setValueText(text);
        const auto title = name + " " + what;
        if (field.getTitle() != title)
            field.setTitle(title);
    };
    show(*density_, amounts.density, "density");
    show(*chance_, amounts.chance, "chance");
}

// A drag shows the length it will set and sets it on release, so nothing overwrites it before then.
void DrumSequencerCardView::refreshSteps() {
    if (stepsHeld_)
        return;
    const int steps = grid_->getStepCount();
    if (steps_->getValue() == steps && steps_->getValueText().isNotEmpty() && !steps_->isEditing() &&
        steps_->getValueText() == juce::String(steps))
        return;
    steps_->setValue(steps);
    steps_->setValueText(juce::String(steps));
}

void DrumSequencerCardView::refreshPages() {
    const int perPage = grid_->getStepsPerPage();
    pages_->setStepsPerPage(perPage);
    pages_->setPages(grid_->getPageCount(), grid_->getPage(), playingStep_ >= 0 ? playingStep_ / perPage : -1,
                     grid_->getStepCount());
    pages_->getFollowPill().setToggleState(followsPages_, juce::dontSendNotification);
}

// One line over the grid says what is missing: hits, a kit, or both. New words fade in; the old ones fade out first.
void DrumSequencerCardView::refreshHint() {
    juce::String wanted;
    if (scratchClip().notes.empty())
        wanted = kStarterHint;
    if (hooksSet_ && grid_->kitRows() == nullptr)
        wanted = wanted.isEmpty() ? juce::String(kNoKitHint) : wanted + ". " + kNoKitHint + " to hear it";
    if (wanted == hintWanted_)
        return;
    hintWanted_ = wanted;
    if (hintShown_.isEmpty() || hint_.value() <= 0.0f) {
        hintShown_ = wanted;
        hint_.setShown(wanted.isNotEmpty());
        return;
    }
    hint_.setShown(false);
    if (hint_.value() <= 0.0f && hint_.onSettled)
        hint_.onSettled();
}

//==============================================================================
void DrumSequencerCardView::resized() {
    const int moveWidth = captionWidth(*this, kMoveCaption);
    const int arrowWidth = StepGridTools::buttonWidth(*left_);
    const int moveGroup = kGroupGap + moveWidth + 2 * arrowWidth + 2;
    host_.toolsRightWidth = StepGridTools::buttonWidth(*putInSong_);
    StepGridTools::setLabelShown(*randomize_, true);
    StepGridTools::setLabelShown(*randomize_,
                                 grid_->patternToolsWidthOfOwn() + StepGridTools::buttonWidth(*randomize_) + moveGroup +
                                         kGroupGap + host_.toolsRightWidth <=
                                     getWidth()); // the die says it alone in a row too narrow for every label
    const int randomizeWidth = StepGridTools::buttonWidth(*randomize_);
    host_.toolsWidth = randomizeWidth + moveGroup;
    const int stepsWidth = steps_->getIdealWidth(kFieldHeight);
    const int stepsCaptionWidth = captionWidth(*this, kStepsCaption);
    host_.patternRowRightWidth = stepsWidth + stepsCaptionWidth;
    if (grid_->getBounds() == getLocalBounds())
        grid_->resized(); // the widths above may be new
    grid_->setBounds(getLocalBounds());

    auto tools = grid_->patternToolsArea();
    randomize_->setBounds(tools.removeFromLeft(randomizeWidth));
    tools.removeFromLeft(kGroupGap);
    moveCaption_ = tools.removeFromLeft(moveWidth);
    left_->setBounds(tools.removeFromLeft(arrowWidth));
    tools.removeFromLeft(2);
    right_->setBounds(tools.removeFromLeft(arrowWidth));
    putInSong_->setBounds(grid_->patternToolsRightArea());

    juce::Rectangle<int> patterns(kPad, kToolsTop + kToolRow + kRowGap, std::max(0, getWidth() - 2 * kPad), kToolRow);
    hintBounds_ = patterns.withY(patterns.getBottom() + kRowGap).withHeight(kStripHeight);
    pages_->setBounds(hintBounds_);
    steps_->setBounds(patterns.removeFromRight(stepsWidth).withSizeKeepingCentre(stepsWidth, kFieldHeight));
    stepsCaption_ = patterns.removeFromRight(stepsCaptionWidth);
    patternCaption_ = patterns.removeFromLeft(captionWidth(*this, kPatternCaption));
    patterns_.setBounds(patterns.removeFromLeft(DrumPatternRow::kWidth));

    auto fields = grid_->patternFieldsArea();
    for (auto [field, caption, text] : {std::tuple{density_.get(), &densityCaption_, kDensityCaption},
                                        std::tuple{chance_.get(), &chanceCaption_, kChanceCaption}}) {
        *caption = fields.removeFromLeft(captionWidth(*this, text));
        const int width = field->getIdealWidth(kFieldHeight);
        field->setBounds(fields.removeFromLeft(width).withSizeKeepingCentre(width, kFieldHeight));
        fields.removeFromLeft(kGroupGap + kGap);
    }
}

void DrumSequencerCardView::paint(juce::Graphics& g) {
    const auto& look = theme::themeOf(*this);
    drumtoolbar::paintCaption(g, look, kMoveCaption, moveCaption_);
    drumtoolbar::paintCaption(g, look, kPatternCaption, patternCaption_);
    drumtoolbar::paintCaption(g, look, kStepsCaption, stepsCaption_);
    drumtoolbar::paintCaption(g, look, kDensityCaption, densityCaption_);
    drumtoolbar::paintCaption(g, look, kChanceCaption, chanceCaption_);
    if (hintShown_.isEmpty() || hint_.value() <= 0.0f)
        return;
    auto area = hintBounds_;
    if (pages_->isVisible()) // between the last page bar and Follow
        area = area.withLeft(area.getX() + pages_->pageBounds(pages_->getPageCount() - 1).getRight() + kGroupGap)
                   .withRight(area.getX() + pages_->getFollowPill().getX() - kGap);
    const auto font = theme::AppLookAndFeel::uiFont(look.type.value + 1.0f);
    if (juce::GlyphArrangement::getStringWidthInt(font, hintShown_) > area.getWidth())
        return;
    g.setFont(font);
    g.setColour(look.colors.textMuted.withMultipliedAlpha(hint_.value()));
    g.drawText(hintShown_, area, juce::Justification::centredLeft, false);
}

//==============================================================================
std::vector<juce::Component*> DrumSequencerCardView::keyboardStops() {
    auto& follow = pages_->getFollowPill();
    const std::vector<juce::Component*> tools{&grid_->getHearNotes().button(),
                                              randomize_.get(),
                                              left_.get(),
                                              right_.get(),
                                              &grid_->getIdeasButton(),
                                              &grid_->getHumaniseField(),
                                              &grid_->getShowAllButton(),
                                              putInSong_.get(),
                                              &patterns_,
                                              &grid_->getStepsCombo(),
                                              steps_.get(),
                                              pages_.get(),
                                              &follow,
                                              grid_.get()};
    std::vector<juce::Component*> stops = tools;
    for (auto* stop : grid_->patternStops())
        if (std::find(tools.begin(), tools.end(), stop) == tools.end())
            stops.push_back(stop);
    stops.push_back(density_.get());
    stops.push_back(chance_.get());
    std::erase_if(stops, [this](juce::Component* stop) {
        if (stop == nullptr || !stop->isEnabled())
            return true;
        for (auto* part = stop; part != nullptr && part != this; part = part->getParentComponent())
            if (!part->isVisible())
                return true;
        return false;
    });
    return stops;
}

void DrumSequencerCardView::focusFirstStep() {
    grid_->showPage(0);
    grid_->setFocusCell({0, 0});
    grid_->grabKeyboardFocus();
}

void DrumSequencerCardView::addTestModeState(juce::DynamicObject& into) const {
    const auto playback = module_.getPlayback();
    into.setProperty("pattern", shown_ + 1);
    into.setProperty("playing", playback.playing);
    into.setProperty("playingPattern", playback.playing ? playback.pattern + 1 : 0);
    into.setProperty("playingStep", playingStep_ + 1);
    into.setProperty("hits", static_cast<int>(scratchClip().notes.size()));
    into.setProperty("steps", grid_->getStepCount());
    into.setProperty("page", grid_->getPage() + 1);
    into.setProperty("rows", grid_->getLaneCount());
    into.setProperty("hasKit", grid_->kitRows() != nullptr);
    into.setProperty("skipped", marks_.skippedCount());
    into.setProperty("added", marks_.addedCount());
    into.setProperty("hint", hintWanted_);
}

} // namespace synth::ui
