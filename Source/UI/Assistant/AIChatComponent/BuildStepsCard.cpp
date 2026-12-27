#include "BuildStepsCard.h"
#include "AI/SongSteps/SongDetailsText.h"
#include "AIChatComponent.h"
#include "CardActionRow.h"
#include "SongSteering.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ReadableText.h"
#include <cmath>

namespace synth {

using songsteps::StepStatus;
using synth::ui::StepIconState;

namespace {

constexpr int kCardBarHeight = 5;
constexpr int kThumbRowHeight = ThumbButton::kSize;
constexpr int kClockWidth = 44;
constexpr int kNowIconSize = 34;
constexpr float kHeightMs = 300.0f;
constexpr int kFeedbackRowHeight = 24;

juce::String cardDot() { return juce::String::fromUTF8(" \xC2\xB7 "); }

int wrappedCardHeight(const juce::Font& font, const juce::String& text, int width) {
    return AIChatComponent::computeWrappedTextHeight(font, text, width);
}

void styleStepsLabel(juce::Label& label, float size, bool bold) {
    label.setFont(juce::Font(size, bold ? juce::Font::bold : juce::Font::plain));
    label.setBorderSize(juce::BorderSize<int>(0));
    label.setMinimumHorizontalScale(1.0f);
    label.setJustificationType(juce::Justification::topLeft);
    label.setInterceptsMouseClicks(false, false);
}

} // namespace

// -- the card
// ------------------------------------------------------------------------------------------------------------

BuildStepsCard::BuildStepsCard(SongSession& sessionIn, Actions actionsIn)
    : SongCardBase(sessionIn.fadeInPending)
    , session(sessionIn)
    , actions(std::move(actionsIn)) {
    session.fadeInPending = false;
    setTitle("Song build");

    for (auto* l : {&titleLabel, &metaLabel, &headerLabel, &clockLabel, &nowLabel, &subLabel, &outcomeLabel})
        addAndMakeVisible(*l);
    styleStepsLabel(titleLabel, 15.0f, true);
    styleStepsLabel(metaLabel, 12.0f, false);
    styleStepsLabel(headerLabel, 12.0f, true);
    styleStepsLabel(clockLabel, 12.0f, false);
    clockLabel.setJustificationType(juce::Justification::topRight);
    styleStepsLabel(nowLabel, 14.0f, true);
    styleStepsLabel(subLabel, 12.0f, false);
    styleStepsLabel(outcomeLabel, 12.0f, false);
    clockLabel.setAccessible(false);
    outcomeLabel.setVisible(false);
    titleLabel.setTitle("Song name");
    metaLabel.setTitle("Tempo, key and length");
    headerLabel.setTitle("Build state");
    nowLabel.setTitle("Current step");
    subLabel.setTitle("Progress");
    addAndMakeVisible(nowIconView);
    addChildComponent(playButton);
    playButton.onClick = [this] {
        if (actions.onPlay)
            actions.onPlay();
    };
    summary.setTrackColourLookup(actions.trackColour);
    addChildComponent(summary);

    stepsFold.setComponentID("songStepsFold");
    addAndMakeVisible(stepsFold);
    stepsFold.setTooltip("Show or hide the steps of this build");
    stepsFold.onOpenRequested = [this](bool open) {
        setListOpen(open, true);
        if (actions.onListToggled)
            actions.onListToggled(openTargetMs > 0.0f);
    };
    addAndMakeVisible(box);
    addChildComponent(offer);
    offer.onAction = [this](int serial, SongChangeOfferView::Action action) {
        if (actions.onOffer)
            actions.onOffer(serial, action);
    };
    offer.onHeightChanged = [this] { layoutChanged(); };
    offerFade_.setFadeOutMs(synth::ui::FadeVisibility::kFadeInMs); // the rows below glide as slowly as they opened
    offerFade_.onFrame = [this] { layoutChanged(); };
    addAndMakeVisible(cancelButton);
    cancelButton.setTitle("Cancel song build");
    cancelButton.setTooltip("Stop building; only the part built so far is charged");
    cancelButton.onClick = [this] {
        if (actions.onCancel)
            actions.onCancel();
    };
    cancelFade_.onFrame = [this] { layoutChanged(); };

    detailsFold.setComponentID("songDetailsFold");
    addChildComponent(detailsFold);
    detailsFold.setTooltip("Show or hide what was built, track by track");
    detailsFold.onOpenRequested = [this](bool open) { setDetailsOpen(open, true); };

    thumbsUpButton.setComponentID("songThumbUp");
    thumbsDownButton.setComponentID("songThumbDown");
    addChildComponent(thumbsUpButton);
    thumbsUpButton.setTitle("This song was good");
    thumbsUpButton.setTooltip("This song was good");
    thumbsUpButton.onClick = [this] { setRating(session.rating == 1 ? 0 : 1); };
    addChildComponent(thumbsDownButton);
    thumbsDownButton.setTitle("This song missed the mark");
    thumbsDownButton.setTooltip("This song missed the mark");
    thumbsDownButton.onClick = [this] { setRating(session.rating == 2 ? 0 : 2); };

    addChildComponent(commentField);
    commentField.setText(session.ratingComment, juce::dontSendNotification);
    commentField.setTitle("Feedback comment");
    commentField.setTooltip("Optional: say why, then press Enter to send");
    commentField.onReturnKey = [this] { notifyRate(); };
    synth::ui::removeHiddenTabStops(commentField);
    addChildComponent(commentSaveButton);
    commentSaveButton.setButtonText("Send");
    commentSaveButton.setTitle("Send feedback comment");
    commentSaveButton.setTooltip("Send your feedback comment");
    commentSaveButton.onClick = [this] { notifyRate(); };

    addChildComponent(detailsRows);
    detailsRows.setTooltip("What was built, track by track. Cmd+C copies it.");
    detailsRows.onShowClip = [this] { showMelodyClip(); };

    detailsFoldFade_.onFrame = [this] { layoutChanged(); };
    thumbsFade_.onFrame = [this] { layoutChanged(); };
    // Added after the thumbs so Tab reaches it in the order the card shows it.
    applyAgainButton.setComponentID("songApplyAgain");
    applyAgainButton.setTitle("Apply this song again");
    applyAgainButton.setTooltip("Add this song to the project again. One Undo takes it back. No uses are spent.");
    applyAgainButton.onClick = [this] { pressApplyAgainOrUndo(); };
    addChildComponent(applyAgainButton);
    buildAgainButton.setComponentID("songBuildAgain");
    buildAgainButton.onClick = [this] {
        if (actions.onBuildAgain)
            actions.onBuildAgain();
    };
    addChildComponent(buildAgainButton);
    buildAgainFade_.onFrame = [this] { layoutChanged(); };
    addChildComponent(statusLabel);
    statusLabel.setComponentID("songStatus");
    statusLabel.setFont(juce::Font(12.0f));
    statusLabel.setInterceptsMouseClicks(false, false);
    statusLabel.setMinimumHorizontalScale(1.0f);
    addChildComponent(conflict);
    conflict.onCancel = [this] {
        const bool hadKeys = conflict.hasKeyboardFocus(true);
        conflictFade_.setShown(false);
        if (hadKeys && applyAgainButton.isShowing())
            applyAgainButton.grabKeyboardFocus();
    };
    conflict.onKeepMine = [this] {
        conflictFade_.setShown(false);
        if (this->actions.onUndo)
            this->actions.onUndo(true);
    };
    conflict.onUndoAll = [this] {
        conflictFade_.setShown(false);
        if (this->actions.onUndo)
            this->actions.onUndo(false);
    };
    statusFade_.onFrame = [this] { layoutChanged(); };
    conflictFade_.onFrame = [this] { layoutChanged(); };
    applyAgainNote.setComponentID("songApplyAgainNote");
    applyAgainNote.setFont(juce::Font(12.0f));
    applyAgainNote.setJustificationType(juce::Justification::topLeft);
    applyAgainNote.setBorderSize({});
    applyAgainNote.setMinimumHorizontalScale(1.0f);
    addChildComponent(applyAgainNote);
    applyAgainFade_.onFrame = [this] { layoutChanged(); };
    applyAgainNoteFade_.onFrame = [this] { layoutChanged(); };
    commentFade_.onFrame = [this] { layoutChanged(); };
    detailsFade_.onFrame = [this] { layoutChanged(); };

    summary.onLayoutChanged = [this] { layoutChanged(); };
    syncBlocks();
    setListOpen(session.listOpen, false);
    detailsFold.setOpen(false);
    progressShown = session.model.progress();
    refresh();
    summary.sectionDetails().bind(session.openSection);
    if (session.phase == SongSession::Phase::built) {
        if (session.detailsOpen)
            setDetailsOpen(true, false);
        commentFade_.setShown(session.rating != 0);
    }
}

BuildStepsCard::~BuildStepsCard() {
    listAnim.stop(vblank);
    barAnim.stop(vblank);
}

juce::String BuildStepsCard::nowText() const { return nowLabel.getText(); }
juce::String BuildStepsCard::progressText() const { return subLabel.getText(); }
juce::String BuildStepsCard::headerText() const { return headerLabel.getText(); }

void BuildStepsCard::setElapsedMs(juce::uint32 ms) {
    const auto text = formatClock(ms);
    if (clockLabel.getText() != text)
        clockLabel.setText(text, juce::dontSendNotification);
}

void BuildStepsCard::syncBlocks() { box.setSteps(session.model.steps()); }

juce::String BuildStepsCard::stateLine() const {
    const auto& m = session.model;
    const juce::String count = "step " + juce::String(m.currentNumber()) + " of " + juce::String(m.total());
    if (m.isFixing())
        return "Checking the result and trying again" + cardDot() + count;
    return m.total() > 0 ? count : juce::String();
}

void BuildStepsCard::refresh() {
    syncBlocks();
    const auto& m = session.model;
    const auto& plan = session.reply.plan;
    const auto phase = session.phase;
    const bool building = phase == SongSession::Phase::building;
    auto& icon = nowIconView;
    const auto& c = colours();

    // The song's name first, then its tempo and key: the same two lines the plan card starts with.
    titleLabel.setText(plan.title.isNotEmpty() ? plan.title : juce::String("Your song"), juce::dontSendNotification);
    const bool built = phase == SongSession::Phase::built;
    // A finished song says its genre and length; the build-time card keeps tempo, key and sections.
    metaLabel.setText(built ? (plan.genre.isNotEmpty() ? plan.genre + cardDot() : juce::String()) + plan.durationText()
                            : songsteps::planMetaText(plan),
                      juce::dontSendNotification);
    metaLabel.setTitle(built ? "Genre and length" : "Tempo, key and length");
    playButton.setVisible(built);
    summary.setVisible(built);
    summary.setPlan(plan);
    for (auto* l : {&headerLabel, &nowLabel, &subLabel, &clockLabel})
        l->setVisible(!built);
    nowIconView.setVisible(!built);

    if (building) {
        headerLabel.setText("Building your song", juce::dontSendNotification);
        const int cur = m.currentIndex();
        if (cur >= 0) {
            const auto& step = m.steps()[(size_t)cur];
            nowLabel.setText(stepLabel(step.info), juce::dontSendNotification);
            const auto kind = m.isFixing() ? songsteps::StepKind::fix : step.info.kind;
            icon.setKind(kind);
            icon.setColour(synth::ui::stepKindColour(c, kind));
            icon.setState(m.isFixing() ? StepIconState::fixing : StepIconState::running);
        } else {
            // No running step: either the step list hasn't arrived yet, or every step is done and the
            // server is assembling the song.
            nowLabel.setText(m.steps().empty() ? "Getting ready" : "Putting your song together",
                             juce::dontSendNotification);
            icon.setKind(songsteps::StepKind::plan);
            icon.setColour(synth::ui::stepKindColour(c, songsteps::StepKind::plan));
            icon.setState(StepIconState::running);
        }
        subLabel.setText(stateLine(), juce::dontSendNotification);
    } else if (phase == SongSession::Phase::built) {
        headerLabel.setText("Your song is ready", juce::dontSendNotification);
        nowLabel.setText(m.resultLine(), juce::dontSendNotification);
        subLabel.setText("Applied as one undo step.", juce::dontSendNotification);
        icon.setColour(c.success);
        icon.setState(StepIconState::done);
    } else {
        const bool cancelled = session.cancelled;
        headerLabel.setText(cancelled ? "Build cancelled" : "Build stopped", juce::dontSendNotification);
        nowLabel.setText(cancelled ? juce::String("You cancelled this build.") : session.failureText,
                         juce::dontSendNotification);
        const int units = session.usesToSay > 0 ? session.usesToSay : session.reply.units;
        // Cancel keeps the build's uses spent (the server stops refunding when the app leaves), and the
        // Cancel tooltip says so; a build that failed on the server's side still says its uses were returned.
        juce::String useLine;
        if (cancelled)
            useLine = "This build used " + juce::String(units) + (units == 1 ? " use." : " uses.");
        else if (m.wasRefunded())
            useLine = "Your " + juce::String(units) + (units == 1 ? " use was" : " uses were") + " returned.";
        if (session.rejectedResult != nullptr)
            useLine = "This build used " + juce::String(units) + (units == 1 ? " use." : " uses.") +
                      " Apply again spends none.";
        subLabel.setText(useLine, juce::dontSendNotification);
        icon.setKind(songsteps::StepKind::fix);
        icon.setColour(c.warning);
        icon.setState(StepIconState::still);
    }
    titleLabel.setColour(juce::Label::textColourId, synth::ui::studioglow::nameColour(c, c.surface));
    metaLabel.setColour(juce::Label::textColourId, c.textMuted);
    nowLabel.setColour(juce::Label::textColourId, c.textPrimary);
    headerLabel.setColour(juce::Label::textColourId, c.textMuted);
    clockLabel.setColour(juce::Label::textColourId, c.textMuted);
    subLabel.setColour(juce::Label::textColourId, c.textMuted);

    const int done = m.finishedCount();
    stepsFold.setSummary(m.total() == 0 ? juce::String()
                                        : juce::String(done) + " of " + juce::String(m.total()) + " done");
    stepsFold.setVisible(m.total() > 0);
    box.setVisible(m.total() > 0 && openMs > 0.0f);
    cancelFade_.setShown(building);
    refreshOffer(building || built);
    detailsFoldFade_.setShown(phase == SongSession::Phase::built);
    thumbsFade_.setShown(phase == SongSession::Phase::built);
    const bool refused = phase == SongSession::Phase::failed && session.rejectedResult != nullptr;
    applyAgainFade_.setShown((built && session.canApplyAgain) || refused);
    refreshBuildAgain();
    // Undo while the song is in the project and can be taken out; Apply again once it is out (or when it cannot be).
    showApplyAgainMode(session.undoable && !session.undone);
    statusLabel.setText(session.undone ? juce::String("Undone") : juce::String::fromUTF8("\xE2\x9C\x93 Applied"),
                        juce::dontSendNotification);
    statusLabel.setTitle(session.undone ? "Undone" : "Applied");
    statusLabel.setColour(juce::Label::textColourId, c.textMuted);
    statusFade_.setShown(built && session.canApplyAgain && session.undoable);
    conflict.applyColours(*this);
    if (!(built && session.undoable && !session.undone))
        conflictFade_.setShown(false);
    const bool noted = (built || phase == SongSession::Phase::failed) && session.notice.isNotEmpty();
    if (noted)
        applyAgainNote.setText(session.notice, juce::dontSendNotification);
    applyAgainNote.setColour(juce::Label::textColourId, session.noticeIsError ? c.warning : c.textMuted);
    synth::theme::applyOutlinedStyle(applyAgainButton, c);
    applyAgainNoteFade_.setShown(noted);
    styleFeedbackControls();
    if (building)
        nowPulse.start(vblank, synth::theme::themeOf(*this), [this] { repaint(nowRowBounds.expanded(8, 4)); });
    else
        nowPulse.stop();
    setElapsedMs(session.elapsedMs(juce::Time::getMillisecondCounter()));

    const float target = m.progress();
    if (std::abs(target - progressShown) > 0.001f) {
        const float from = progressShown;
        barAnim.start(
            vblank, synth::ui::motionMs(200.0, 80.0), synth::ui::easeOutCubic,
            [this, from, target](float t) {
                progressShown = from + (target - from) * t;
                repaint();
            },
            [this, target] {
                progressShown = target;
                repaint();
            });
    }
    layoutChanged();
}

// The price is on the button, filled with the accent as on the plan card's Build.
void BuildStepsCard::refreshBuildAgain() {
    const int units = session.reply.units;
    const auto uses = juce::String(units) + (units == 1 ? " use" : " uses");
    buildAgainButton.setButtonText("Build again" + cardDot() + uses);
    buildAgainButton.setTitle("Build again, " + uses);
    buildAgainButton.setTooltip("Spend " + uses + " to build this song again");
    const auto& c = colours();
    buildAgainButton.setColour(juce::TextButton::buttonColourId, c.accent);
    buildAgainButton.setColour(juce::TextButton::textColourOffId,
                               synth::theme::readableTextOn(c.accent, c.textPrimary));
    buildAgainFade_.setShown(session.phase == SongSession::Phase::failed && !session.holdActions);
}

void BuildStepsCard::setListOpen(bool open, bool animate) {
    openTargetMs = open ? kHeightMs : 0.0f;
    session.listOpen = open;
    stepsFold.setOpen(open);
    box.setBlocksFocusable(open);

    const bool canAnimate = animate && synth::ui::FadeVisibility::canAnimateIn(this);
    if (!canAnimate) {
        listAnim.stop(vblank);
        openMs = openTargetMs;
        layoutChanged();
        return;
    }
    // Reduce Motion plays the same timeline as a short fade; the height still follows it.
    const float from = openMs;
    const float to = openTargetMs;
    const double length = synth::ui::motionMs((double)std::abs(to - from), 80.0);
    listAnim.start(
        vblank, juce::jmax(1.0, length), [](float t) { return t; },
        [this, from, to](float t) {
            openMs = from + (to - from) * t;
            layoutChanged();
        },
        [this, to] {
            openMs = to;
            layoutChanged();
        });
}

void BuildStepsCard::parentHierarchyChanged() {
    SongCardBase::parentHierarchyChanged();
    styleFeedbackControls();
    refreshBuildAgain();
}

// Label, icon and chip colours are set from the theme in refresh(), so a theme switch has to run it again.
void BuildStepsCard::lookAndFeelChanged() { refresh(); }

void BuildStepsCard::styleFeedbackControls() {
    const auto& c = colours();
    thumbsUpButton.setSelected(session.rating == 1);
    thumbsDownButton.setSelected(session.rating == 2);
    commentField.setTextToShowWhenEmpty("Optional: why? (Enter to send)", c.textMuted);
}

void BuildStepsCard::setRating(int rating) {
    session.rating = rating;
    styleFeedbackControls();
    commentFade_.setShown(rating != 0);
    layoutChanged();
    notifyRate();
}

void BuildStepsCard::notifyRate() {
    if (actions.onRate)
        actions.onRate(session.rating, commentField.getText());
}

// The details text is laid out the first time the panel opens, not when the card is built.
void BuildStepsCard::setDetailsOpen(bool open, bool animate) {
    session.detailsOpen = open;
    if (open)
        fillDetails(); // read again at each opening: the melody's clip may have gone since
    detailsFold.setOpen(open);
    detailsFade_.setShown(open);
    if (animate)
        layoutChanged();
}

void BuildStepsCard::fillDetails() {
    detailsFilled = true;
    auto details = songsteps::SongDetails::fromVar(session.details);
    if (details.isEmpty())
        details = songsteps::SongDetails::fromPlainText(session.detailsText);
    const bool clipThere = actions.melodyClipPresent && actions.melodyClipPresent();
    detailsRows.setDetails(details, clipThere, actions.trackColour);
}

// Show clip: the host scrolls the timeline to the melody's clip. A clip that has gone since the row was drawn turns the
// row into "not in this project".
void BuildStepsCard::showMelodyClip() {
    if (actions.onShowMelodyClip && actions.onShowMelodyClip())
        return;
    fillDetails();
    layoutChanged();
}

int BuildStepsCard::detailsPanelHeight(int inner) const {
    return detailsFilled ? detailsRows.heightFor(inner) : 2 * SongDetailsRows::kPadY;
}

// The Details fold, its panel, the thumbs row and the comment row: each opens with its own fade and a height that
// follows it.
int BuildStepsCard::feedbackHeight(int inner) const {
    const float fold = detailsFoldFade_.progress();
    const float thumbs = thumbsFade_.progress();
    return juce::roundToInt((float)(synth::ui::kFoldSectionHeaderHeight + kGap) * fold) +
           juce::roundToInt((float)(detailsPanelHeight(inner) + kGap) * detailsFade_.progress() * fold) +
           juce::roundToInt((float)(kThumbRowHeight + kGap) * thumbs) +
           juce::roundToInt((float)(kFeedbackRowHeight + kGap) * commentFade_.progress() * thumbs);
}

float BuildStepsCard::heightReveal() const {
    return synth::ui::easeOutCubic(juce::jlimit(0.0f, 1.0f, openMs / kHeightMs));
}

// The finished song's top: Play, the name behind its green LED, "Genre, length", then the pills, the sections strip and
// the track dots across the card. Returns the y the next row starts at.
int BuildStepsCard::layoutBuiltHeader(int inner, bool apply) {
    constexpr int kLedGutter = 16;
    const int playSize = SongPlayButton::kSize;
    const int nameX = playSize + kGap + kLedGutter;
    const int nameW = inner - nameX;
    int y = kPadding;
    const int titleW = nameW - titleReserve_;
    const int nameH = juce::jmax(18, wrappedCardHeight(titleLabel.getFont(), titleLabel.getText(), titleW));
    const int metaH = juce::jmax(16, wrappedCardHeight(metaLabel.getFont(), metaLabel.getText(), nameW));
    const int block = nameH + 2 + metaH;
    const int rowH = juce::jmax(playSize, block);
    if (apply) {
        playButton.setBounds(kPadding, y + (rowH - playSize) / 2, playSize, playSize);
        const int textY = y + (rowH - block) / 2;
        titleLabel.setBounds(kPadding + nameX, textY, titleW, nameH);
        metaLabel.setBounds(kPadding + nameX, textY + nameH + 2, nameW, metaH);
        ledBounds = {kPadding + playSize + kGap, textY + (18 - 8) / 2, 8, 8};
    }
    y += rowH + kGap;
    const int summaryH = summary.heightFor(inner);
    if (apply)
        summary.setBounds(kPadding - SongCardSummary::kSideRoom, y, inner + 2 * SongCardSummary::kSideRoom, summaryH);
    y += summaryH + kGap;
    if (apply)
        barBounds = {};
    return y;
}

int BuildStepsCard::layoutFor(int width, bool apply) {
    const int inner = juce::jmax(60, width - kPadding * 2);
    int y = kPadding;

    if (isBuilt()) {
        y = layoutBuiltHeader(inner, apply);
    } else {
        if (apply)
            ledBounds = {};
        // The song's name first (with the clock at the right), then tempo and key.
        const int titleW = inner - kClockWidth - kGap;
        const int titleH = juce::jmax(18, wrappedCardHeight(titleLabel.getFont(), titleLabel.getText(), titleW));
        if (apply) {
            titleLabel.setBounds(kPadding, y, titleW, titleH);
            clockLabel.setBounds(kPadding + inner - kClockWidth, y, kClockWidth, 16);
        }
        y += titleH + 2;
        const int metaH = juce::jmax(16, wrappedCardHeight(metaLabel.getFont(), metaLabel.getText(), inner));
        if (apply)
            metaLabel.setBounds(kPadding, y, inner, metaH);
        y += metaH + kGap;

        if (apply)
            headerLabel.setBounds(kPadding, y, inner, 16);
        y += 16 + kGap;

        const int textX = kNowIconSize + kGap;
        const int textW = inner - textX;
        const int nowH = wrappedCardHeight(nowLabel.getFont(), nowLabel.getText(), textW);
        const int subH =
            subLabel.getText().isEmpty() ? 0 : wrappedCardHeight(subLabel.getFont(), subLabel.getText(), textW);
        const int nowBlock = juce::jmax(kNowIconSize, nowH + (subH > 0 ? subH + 2 : 0));
        if (apply) {
            nowRowBounds = {kPadding, y, inner, nowBlock};
            nowIconView.setBounds(kPadding, y + (nowBlock - kNowIconSize) / 2, kNowIconSize, kNowIconSize);
            nowLabel.setBounds(kPadding + textX, y + (nowBlock - nowH - (subH > 0 ? subH + 2 : 0)) / 2, textW, nowH);
            subLabel.setBounds(kPadding + textX, nowLabel.getBottom() + 2, textW, subH);
        }
        y += nowBlock + kGap;

        if (apply)
            barBounds = {kPadding, y, inner, kCardBarHeight};
        y += kCardBarHeight + kGap;
    }

    // Fold one: Steps. The box grows and fades with the fold's timeline.
    const bool hasSteps = !session.model.steps().empty();
    if (apply)
        stepsFold.setBounds(kPadding, y, inner, synth::ui::kFoldSectionHeaderHeight);
    if (hasSteps) {
        y += synth::ui::kFoldSectionHeaderHeight;
        const float reveal = heightReveal();
        const int boxFull = box.heightFor(inner);
        const int boxNow = juce::roundToInt((float)boxFull * reveal);
        if (apply) {
            box.setBounds(kPadding, y + juce::roundToInt(4.0f * reveal), inner, boxNow);
            box.setAlpha(reveal);
            box.setVisible(boxNow > 0);
        }
        if (boxNow > 0)
            y += juce::roundToInt(4.0f * reveal) + boxNow;
        y += kGap;
    }

    // The change being talked about opens at its full size, and the rows under it glide down as it fades in.
    if (apply)
        offer.setBounds(kPadding, y, inner, offer.heightFor(inner));
    y += offerSlot(inner);

    // Fold two (built): Details, and under everything the thumbs and their comment.
    if (apply) {
        detailsFold.setBounds(kPadding, y, inner, synth::ui::kFoldSectionHeaderHeight);
        const float fold = detailsFoldFade_.progress();
        const int panelY = y + juce::roundToInt((float)(synth::ui::kFoldSectionHeaderHeight + kGap) * fold);
        detailsRows.setBounds(kPadding, panelY, inner, detailsPanelHeight(inner));
        const int thumbsY =
            panelY + juce::roundToInt((float)(detailsPanelHeight(inner) + kGap) * detailsFade_.progress() * fold);
        // Icon-only, at the right end of the row (the card content's right edge), like the rating of the chat apps.
        const int right = kPadding + inner;
        thumbsDownButton.setBounds(right - ThumbButton::kSize, thumbsY, ThumbButton::kSize, kThumbRowHeight);
        thumbsUpButton.setBounds(right - 2 * ThumbButton::kSize - ThumbButton::kGap, thumbsY, ThumbButton::kSize,
                                 kThumbRowHeight);
        const int commentY = thumbsY + kThumbRowHeight + kGap;
        auto commentRow = juce::Rectangle<int>(kPadding, commentY, inner, kFeedbackRowHeight);
        commentSaveButton.setBounds(commentRow.removeFromRight(55).reduced(2));
        commentField.setBounds(commentRow.reduced(2));
    }
    y += feedbackHeight(inner);

    // The same action row as the other AI cards (CardActionRow): Cancel is the outlined stop button at the far left.
    // Cancel while building, Apply again once built, Build again after a build with no song: one row, whichever is
    // showing. A build that ended keeps the row's height while its button fades in.
    const bool ended = session.phase == SongSession::Phase::failed;
    const float rowShown = ended ? 1.0f : juce::jmax(cancelFade_.progress(), applyAgainFade_.progress());
    const int actionH = juce::roundToInt((float)(synth::ui::cardactions::kRowHeight + kGap) * rowShown);
    if (apply) {
        const int buttonWidth = synth::ui::cardactions::fitWidth(applyAgainButton, 10, 64);
        statusLabel.setBounds(kPadding, y, juce::jmax(0, inner - buttonWidth - 2 * synth::ui::cardactions::kButtonGap),
                              synth::ui::cardactions::kRowHeight);
        synth::ui::cardactions::Row row;
        row.link = &cancelButton;
        row.linkWidth = cancelButton.getIdealWidth();
        row.middle = &applyAgainButton;
        row.middleWidth = synth::ui::cardactions::fitWidth(applyAgainButton, 10, 64);
        if (ended) {
            row.primary = &buildAgainButton;
            row.primaryWidth = synth::ui::cardactions::fitWidth(buildAgainButton, 10, 64);
        }
        synth::ui::cardactions::layout({kPadding, y, inner, synth::ui::cardactions::kRowHeight}, row);
    }
    y += actionH;
    const int noteFull = applyAgainNote.getText().isEmpty()
                             ? 0
                             : wrappedCardHeight(applyAgainNote.getFont(), applyAgainNote.getText(), inner);
    if (apply)
        applyAgainNote.setBounds(kPadding, y, inner, noteFull);
    y += juce::roundToInt((float)(noteFull + kGap) * applyAgainNoteFade_.progress());
    // The Undo question opens under the line, at its full size, and the card grows to it as it fades in.
    if (apply)
        conflict.setBounds(kPadding, y, inner, conflict.heightFor(inner));
    y += conflictSlot(inner);
    return y - kGap + kPadding;
}

int BuildStepsCard::offerSlot(int width) {
    return offerFade_.progress() > 0.0f
               ? juce::roundToInt((float)(offer.heightFor(width) + kGap) * offerFade_.progress())
               : 0;
}

void BuildStepsCard::refreshOffer(bool canShow) {
    const bool shown = canShow && session.steering != nullptr && session.steering->view.shown;
    if (shown)
        offer.setView(session.steering->view);
    offer.applyColours(*this);
    offerFade_.setShown(shown);
}

// A part made again says so ("Rewriting Bass"); every other step keeps the server's words.
juce::String BuildStepsCard::stepLabel(const songsteps::StepInfo& step) const {
    return session.steering != nullptr ? session.steering->labelOf(step) : step.label;
}

int BuildStepsCard::conflictSlot(int width) const {
    return juce::roundToInt((float)(conflict.heightFor(width) + kGap) * conflictFade_.progress());
}

// The one button of a built song: Undo while the song is in the project, Apply again after it is taken out. The old
// word fades out and the new one in, so the button does not change under the pointer.
void BuildStepsCard::showApplyAgainMode(bool undoMode) {
    if (undoModeShown_ == undoMode)
        return;
    undoModeShown_ = undoMode;
    // A keyboard user on the button stays on it while its word changes (Cmd+Z, Return).
    const bool hadKeys = applyAgainButton.hasKeyboardFocus(false);
    auto refocus = [this, hadKeys] {
        if (hadKeys && applyAgainButton.isShowing())
            applyAgainButton.grabKeyboardFocus();
    };
    auto set = [this] {
        applyAgainButton.setButtonText(undoModeShown_ ? "Undo" : "Apply again");
        applyAgainButton.setTitle(undoModeShown_ ? "Undo song" : "Apply this song again");
        applyAgainButton.setTooltip(undoModeShown_
                                        ? "Take this song out of the project. It is one step: Cmd+Z brings it back"
                                        : "Put this song back into the project. No uses are spent.");
        layoutChanged();
    };
    if (!applyAgainFade_.isShown()) {
        set();
        return;
    }
    applyAgainFade_.setShown(false);
    if (!applyAgainFade_.isFading()) {
        set();
        applyAgainFade_.setShown(true);
        refocus();
        return;
    }
    applyAgainFade_.onHidden = [this, set, refocus] {
        applyAgainFade_.onHidden = nullptr;
        set();
        applyAgainFade_.setShown(true);
        refocus();
    };
}

void BuildStepsCard::pressApplyAgainOrUndo() {
    if (!undoModeShown_) {
        if (actions.onApplyAgain)
            actions.onApplyAgain();
        return;
    }
    if (conflictFade_.isShown())
        return;
    if (actions.probeUndo)
        if (const auto conflicts = actions.probeUndo(); !conflicts.empty()) {
            conflict.setConflicts(conflicts);
            conflictFade_.setShown(true);
            layoutChanged();
            conflict.focusFirstButton();
            return;
        }
    if (actions.onUndo)
        actions.onUndo(true);
}

void BuildStepsCard::paint(juce::Graphics& g) {
    SongCardBase::paint(g);
    const auto& theme = synth::theme::themeOf(*this);
    const auto& c = theme.colors;
    namespace glow = synth::ui::studioglow;
    // The name's halo sits under the label's own text, in the colour the label draws.
    glow::paintTextGlow(g, titleLabel.getText(), titleLabel.getBounds(), titleLabel.getFont(),
                        juce::Justification::topLeft, glow::nameColour(c, c.surface), theme);
    if (nameLedShown())
        glow::paintLed(g, ledBounds.toFloat().getCentre(), 4.0f, c.success, 1.0f, theme);
    if (nowPulse.isRunning()) {
        g.setColour(c.accent.withAlpha(0.12f * nowPulse.level()));
        g.fillRoundedRectangle(nowRowBounds.toFloat().expanded(6.0f, 3.0f), 8.0f);
    }
    const auto bar = barBounds.toFloat();
    if (bar.isEmpty())
        return;
    g.setColour(c.border);
    g.fillRoundedRectangle(bar, bar.getHeight() / 2.0f);
    g.setColour(session.phase == SongSession::Phase::failed ? c.warning : c.accent);
    g.fillRoundedRectangle(bar.withWidth(juce::jmax(bar.getHeight(), bar.getWidth() * progressShown)),
                           bar.getHeight() / 2.0f);
}

} // namespace synth
