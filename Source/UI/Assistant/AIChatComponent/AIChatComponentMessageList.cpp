#include "AIChatComponent.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditPlanCard.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentKnowledgeParts.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "AIChatTitleBar.h"
#include "AiCardDragSource.h"
#include "Branding.h"
#include "BuildStepsCard.h"
#include "CardReplyViews.h"
#include "ChatEmptyState.h"
#include "EditVersionViews.h"
#include "FollowUpRow.h"
#include "SelectableChatText.h"
#include "SelectionSentLine.h"
#include "SongPlanCard.h"
#include "ThinkingDots.h"
#include "UI/Assistant/AIChatComponent/CardUndoState.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Chrome/Badge/Badge.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/TrackColour.h"
#include <thread>

namespace synth {

// Concern: message list rendering -- chat bubbles (each with at most one edit-plan card, defined in
// AIChatComponentEditPlanCard.cpp), and the panel's resized() layout loop that positions them (resized() dynamic_casts
// to MessageBubble*, so it has to live alongside its full definition rather than in the general layout code).

//==============================================================================
class AIChatComponent::MessageBubble
    : public juce::Component
    , public CardReplyTarget
    , public WordReplyTarget {
public:
    MessageBubble(const MessageData& data, std::function<bool()> applyPlan, AIChatNotice::Actions noticeActions,
                  EditPlanCard::RateCallback onRate, std::function<void(bool)> onFoldChanged, SongHooks songHooks = {},
                  CardUndoHooks cardHooks = {}, CardReplyHooks replyHooks = {}, WordReplyHooks wordHooks = {},
                  EditBubbleSpec editSpec = {})
        : messageId(data.id)
        , onFoldChangedCallback(std::move(onFoldChanged)) {
        role = data.role;
        text = data.text;
        responseMs = data.responseMs;

        // The bubble itself is the list item and speaks the whole message (see
        // createAccessibilityHandler); the text view inside is a Tab stop for selecting and copying.
        setTitle(EditWatch::spokenName(data));
        // The text is a read-only editor (SelectableChatText): the mouse selects it, Cmd+C copies, Cmd+A selects all,
        // and a right click offers Copy. It always holds the whole text at full height; textClip shows the first six
        // lines of it while the message is folded, so nothing is ever cut with an ellipsis.
        textView.setMessage(text, juce::Label().getFont(), themeColors().textPrimary);
        textView.setTitle("Message text");
        textView.setComponentID("chatMessageText");
        textView.setTooltip("Drag to select, Cmd+C to copy");
        textView.onFocusChanged = [this] { repaint(); };
        addAndMakeVisible(textClip);
        textClip.setInterceptsMouseClicks(false, true);
        textClip.addAndMakeVisible(textView);
        if (role == "assistant" && !data.notice)
            textView.enableNameLinks(); // names of parts in an answer are links (ChatNameLinks.h)

        unfolded = data.textUnfolded;
        foldFraction = unfolded ? 1.0f : 0.0f;
        foldLink.setWantsKeyboardFocus(true);
        foldLink.onClick = [this] { toggleFold(); };
        updateFoldLinkTexts();
        addChildComponent(foldLink);

        // One card per answer that carries a plan, whatever it holds (a patch, timeline ops, or
        // both); a refused plan still gets its card, showing why, with no Apply. A song message
        // has its song card instead: the built song is already applied, and that card carries the
        // details and the thumbs the edit-plan card would.
        if (data.notice) {
            notice = std::make_unique<AIChatNotice>(data.notice, std::move(noticeActions));
            addAndMakeVisible(*notice);
        } else if (data.song)
            createSongCard(data.song, std::move(songHooks), std::move(onRate));
        else if (data.planJson.isNotEmpty()) {
            planCard =
                std::make_unique<EditPlanCard>(data, std::move(applyPlan), std::move(onRate), std::move(cardHooks));
            addAndMakeVisible(*planCard);
        }
        addReplyViews(data, std::move(replyHooks));
        addWordViews(data, std::move(wordHooks));
        if (editSpec.active) { // a user message can be edited, and carries the versions an edit left
            edit = std::make_unique<UserEditViews>(*this, std::move(editSpec));
            edit->onLayoutChanged = [this] { relayoutList(); };
        }
        if (data.selection != nullptr && role == "user" && !data.notice) { // what was selected when it was sent
            selectionLine = std::make_unique<SelectionSentLine>(*data.selection);
            addAndMakeVisible(*selectionLine);
            setDescription(getDescription() + " " + selectionLine->getTitle());
        }
        if (data.fromAgent && role == "user" && !data.notice) { // an outside agent sent it, not the person
            agentBadge = std::make_unique<synth::ui::Badge>(synth::ui::BadgeKind::FromAgent);
            agentBadge->setComponentID("chatAgentBadge");
            addAndMakeVisible(*agentBadge);
            setDescription(
                (getDescription() + " " + synth::ui::badgeText(synth::ui::BadgeKind::FromAgent) + ".").trim());
        }
    }

    ~MessageBubble() override { foldAnim.stop(vblank); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::listItem);
    }

    // AIChatComponent::resized() reads this to decide which side of the message list gets the
    // gutter (user bubbles hug the right edge, assistant bubbles the left) — see its layout loop.
    bool isUserRole() const { return role == "user"; }

    void lookAndFeelChanged() override { applyThemeColours(); }
    void parentHierarchyChanged() override { applyThemeColours(); }

    void paint(juce::Graphics& g) override {
        if (notice)
            return; // the notice paints its own panel
        auto b = getLocalBounds().reduced(2).toFloat();
        bool isUser = (role == "user");

        // Every bubble colour comes from the theme's tokens (ChatPalette.h): the user bubble tints with the accent, the
        // assistant one with the raised surface, both faded through the same alpha gradient on every theme.
        const auto palette = synth::ui::chatPaletteFor(*this);
        const juce::Colour baseColour = isUser ? palette.userBubble : palette.assistantBubble;
        const juce::Colour borderColour = themeColors().border;
        const juce::Colour roleColour = isUser ? palette.userRole : palette.mutedText;
        const juce::Colour timestampColour = palette.mutedText;

        juce::ColourGradient grad(baseColour.withAlpha(0.3f), b.getX(), b.getY(), baseColour.withAlpha(0.1f),
                                  b.getRight(), b.getBottom(), false);

        g.setGradientFill(grad);
        g.fillRoundedRectangle(b, 10.0f);

        g.setColour(borderColour);
        g.drawRoundedRectangle(b, 10.0f, 1.0f);

        // Role indicator (+ optional elapsed-wait marker on assistant bubbles). Reserved within
        // the SAME outer padding + role-band height resized() clears for textView below, so the
        // role text and the message text never overlap.
        if (cardOnly())
            return;
        auto content = getLocalBounds().reduced(kOuterPadding);
        auto roleBand = content.removeFromTop(kRoleBandHeight).toFloat();
        g.setColour(roleColour);
        g.setFont(juce::Font(10.0f, juce::Font::italic));
        g.drawText(isUser ? "YOU" : "AI", roleBand, juce::Justification::centredLeft);

        if (!isUser && responseMs >= 0) {
            g.setColour(timestampColour);
            g.drawText(AIChatComponent::formatResponseTime(responseMs), roleBand, juce::Justification::centredRight);
        }
    }

    void applyThemeColours() { textView.setTextColour(themeColors().textPrimary); }

    void paintOverChildren(juce::Graphics& g) override {
        // The card a reply builds on stays lit: an accent edge of its own, never studioglow (which is off in Flat depth
        // and under Reduce Motion, where this state must still show).
        const float edge = litFade_ != nullptr ? litFade_->alpha() : (cardLit ? 1.0f : 0.0f);
        if (edge > 0.0f && card() != nullptr) {
            g.setColour(themeColors().accent.withMultipliedAlpha(edge));
            g.drawRoundedRectangle(card()->getBounds().toFloat().expanded(2.0f), 8.0f, 2.0f);
        }
        if (textView.focusedByKeyboard() && synth::ui::focusMarksShown())
            synth::ui::paintFocusRingAlways(g, getLocalBounds().reduced(2).toFloat(), *this, 10.0f);
    }

    const synth::theme::Colors& themeColors() const {
        static const synth::theme::Colors defaults;
        const auto* lf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&getLookAndFeel());
        return lf != nullptr ? lf->getTheme().colors : defaults;
    }

    void resized() override {
        auto b = getLocalBounds().reduced(kOuterPadding);

        // Headroom for the role label/timestamp paint() draws above — see its matching
        // getLocalBounds().reduced(kOuterPadding) + removeFromTop(kRoleBandHeight). Without this,
        // textView started at the same y the role band paints into and clipped/overlapped it.
        if (agentBadge) // in the role band, after "YOU"
            agentBadge->setBounds(agentBadge->getIdealBounds().withPosition(b.getX() + kAgentBadgeX, b.getY()));
        if (!cardOnly())
            b.removeFromTop(kRoleBandHeight + kRoleContentGap);
        const int contentWidth = b.getWidth();
        if (topRow) {
            topRow->setBounds(b.removeFromTop(kTopRowHeight));
            b.removeFromTop(kTopRowGap);
        }
        if (selectionLine) {
            selectionLine->setBounds(b.removeFromTop(kTopRowHeight));
            b.removeFromTop(kTopRowGap);
        }
        if (sentList) {
            sentList->setBounds(b.removeFromTop(sentList->heightFor(contentWidth)));
            b.removeFromTop(kTopRowGap);
        }

        if (edit) {
            edit->placeHeader();
            edit->placeNote(b);
            edit->placeQuestion(b);
        }

        if (planCard) {
            planCard->setBounds(b.removeFromBottom(planCard->getRequiredHeight(b.getWidth())));
            b.removeFromBottom(kRoleContentGap);
        }

        if (songCard) {
            songCard->setBounds(b.removeFromBottom(songCard->getRequiredHeight(b.getWidth())));
            b.removeFromBottom(kRoleContentGap);
        }

        if (notice)
            notice->setBounds(b.removeFromBottom(notice->getRequiredHeight(contentWidth)));

        if (corner)
            corner->place();
        if (cardOnly()) {
            textClip.setVisible(false);
            foldLink.setVisible(false);
            return;
        }
        textClip.setVisible(!textHidden());
        const TextMetrics m = measureText(contentWidth);
        textClip.setBounds(b.removeFromTop(textHidden() ? 0 : visibleTextHeight(m)));
        // One spare line below the measured text so the label's own line count never falls short.
        textView.setBounds(0, 0, contentWidth, m.fullHeight + (int)std::ceil(textView.getFont().getHeight()));
        if (markOverlay)
            markOverlay->setBounds(textClip.getBounds());
        if (edit)
            edit->placeEditor(b);

        foldLink.setVisible(m.foldable && !textHidden());
        if (m.foldable)
            foldLink.setBounds(b.removeFromTop(kFoldLinkHeight));
    }

    int getRequiredHeight(int width) {
        int contentWidth = width - kOuterPadding * 2;
        if (notice)
            return notice->getRequiredHeight(contentWidth) + kOuterPadding * 2;
        const int topRowHeight =
            (topRow ? kTopRowHeight + kTopRowGap : 0) + (selectionLine ? kTopRowHeight + kTopRowGap : 0);
        if (cardOnly())
            return songCard->getRequiredHeight(contentWidth) + kOuterPadding * 2 + topRowHeight;
        const TextMetrics m = measureText(contentWidth);
        int textHeight = textHidden() ? 0 : visibleTextHeight(m) + (m.foldable ? kFoldLinkHeight : 0);
        if (sentList)
            textHeight += sentList->heightFor(contentWidth) + kTopRowGap;
        // Outer padding (top+bottom) + the role band + the gap below it, on top of the wrapped
        // message text — see resized()'s matching reservation.
        int height = textHeight + kOuterPadding * 2 + kRoleBandHeight + kRoleContentGap + topRowHeight;

        if (planCard)
            height += kRoleContentGap + planCard->getRequiredHeight(contentWidth);

        if (songCard)
            height += kRoleContentGap + songCard->getRequiredHeight(contentWidth);

        if (edit)
            height += edit->extraHeight(contentWidth);

        return juce::jmax(40, height);
    }

    // The song card of this message, whichever the session's phase calls for; re-read from the session by
    // refreshSong().
    SongCardBase* getSongCard() const { return songCard; }
    bool showsPlanCard() const { return songPlanCard != nullptr; }
    // A finished song is its card alone: the card carries the name, so the bubble draws no "Built ..." line and no role
    // band above it.
    bool cardOnly() const { return notice != nullptr || (buildCard != nullptr && buildCard->isBuilt()); }
    // The clear space under what the bubble draws, so a thing placed after it measures from the reply itself.
    int visibleBottomInset() const { return cardOnly() ? kOuterPadding : 2; }

    // Brings the card up to date with its session. A change of phase that swaps the card (plan to build) is a rebuild
    // of the whole list, done by the caller; this only refreshes the card showing.
    void refreshSong() {
        if (songPlanCard)
            songPlanCard->refresh();
        if (buildCard)
            buildCard->refresh();
        resized(); // a finished song drops the bubble's own text line
        repaint();
    }

    // Reply on a card (CardReplyViews.h): the corner button, the quote line of a reply, the "On top of" link of an
    // answer.
    std::int64_t replyMessageId() const override { return messageId; }
    void setCardLit(bool lit, bool animate) override {
        if (lit == cardLit)
            return;
        cardLit = lit;
        if (animate && litFade_ == nullptr) {
            litFade_ = std::make_unique<synth::ui::ShownFade>(*this);
            litFade_->onFrame = [this] { repaint(); };
            litFade_->jumpTo(lit ? 0.0f : 1.0f);
        }
        if (animate)
            litFade_->fadeTo(lit ? 1.0f : 0.0f, lit ? 160.0 : 320.0, synth::ui::easeOutCubic);
        else
            litFade_.reset();
        repaint();
    }
    int cardHeadY() const override { return card() != nullptr ? card()->getY() : 0; }
    void focusOfChildComponentChanged(FocusChangeType) override {
        if (corner)
            corner->refresh();
        if (edit)
            edit->refresh();
    }
    void refreshReply() override {
        if (corner)
            corner->refresh();
    }
    juce::Button* replyButton() const override { return corner ? &corner->button() : nullptr; }
    bool replyRevealed() const override { return corner && corner->isRevealed(); }
    juce::Component* replyTopRow() const override { return topRow.get(); }
    juce::Component* replyCard() const override { return card(); }

    // Reply on words (WordReplyViews.h): the marks over the text and the quotes above a sent reply.
    std::int64_t wordMessageId() const override { return messageId; }
    void refreshWordMarks() override {
        if (markOverlay)
            markOverlay->repaint();
        if (sentList)
            sentList->repaint();
    }
    SelectableChatText* wordText() override { return &textView; }
    juce::Component* wordSentList() override { return sentList.get(); }

    // Whether this bubble shows an edit-plan card (test hook).
    bool hasEditPlanCard() const { return planCard != nullptr; }
    EditPlanCard* getPlanCard() const { return planCard.get(); }

    // Whether the text is longer than the fold, at this bubble width (test hook).
    bool isFoldable(int width) { return measureText(width - kOuterPadding * 2).foldable; }

public:
    static constexpr int kReplyInset = 8; // where a reply's text and cards start from the left

private:
    juce::Component* card() const {
        return songCard != nullptr ? static_cast<juce::Component*>(songCard) : planCard.get();
    }

    void addReplyViews(const MessageData& data, CardReplyHooks hooks) {
        if (hooks.onReply && card() != nullptr) {
            // The card keeps the corner free to the right of its title, so the button never covers it.
            if (planCard)
                planCard->setTitleReserve(CardReplyCorner::kTitleReserve);
            if (songCard)
                songCard->setTitleReserve(CardReplyCorner::kTitleReserve);
            corner = std::make_unique<CardReplyCorner>(*this, *card(), std::move(hooks.onReply));
            if (CardReply::isTarget(data))
                cardDrag = std::make_unique<AiCardDragSource>(*card(), data.id, CardReply::titleOf(data));
        }
        if (data.replyTitle.isEmpty() || data.notice)
            return;
        if (role == "user") {
            topRow = std::make_unique<ReplyQuoteLine>(data.replyTitle);
            setDescription("In reply to " + data.replyTitle);
        } else if (hooks.onTargetClick) {
            topRow = std::make_unique<OnTopOfRow>(data.replyTitle, std::move(hooks.onTargetHover),
                                                  std::move(hooks.onTargetClick));
        }
        if (topRow)
            addAndMakeVisible(*topRow);
    }

    // The words of this message can be replied to; a user message that carries replies shows them above its own words.
    void addWordViews(const MessageData& data, WordReplyHooks hooks) {
        if (data.notice)
            return;
        textView.onReplyToWords = std::move(hooks.onReplyTo);
        if (hooks.marks) {
            markOverlay = std::make_unique<WordMarkOverlay>(textView, std::move(hooks.marks));
            addAndMakeVisible(*markOverlay); // beside the clip, never in it: the clip holds only the text view
        }
        if (data.wordReplies == nullptr || data.wordReplies->empty() || role != "user")
            return;
        sentList = std::make_unique<WordReplySentList>(*data.wordReplies, std::move(hooks.onQuoteHover));
        addAndMakeVisible(*sentList);
        setDescription(getDescription() + " " + sentList->getDescription());
        if (text.isEmpty())
            textView.setWantsKeyboardFocus(false);
    }

    // A message with only replies has no words of its own to show.
    bool textHidden() const { return (text.isEmpty() && sentList != nullptr) || (edit && edit->editing()); }

    void createSongCard(const std::shared_ptr<SongSession>& session, SongHooks hooks,
                        EditPlanCard::RateCallback onRate) {
        const auto phase = session->phase;
        const bool planning = phase == SongSession::Phase::ready || phase == SongSession::Phase::replanning ||
                              phase == SongSession::Phase::dismissed;
        if (planning) {
            SongPlanCard::Actions actions{hooks.onBuild, hooks.onReplan, hooks.onCancelPlan, hooks.onPlace};
            songPlanCard = std::make_unique<SongPlanCard>(*session, std::move(actions));
            songCard = songPlanCard.get();
        } else {
            BuildStepsCard::Actions actions;
            actions.onCancel = hooks.onCancelBuild;
            actions.onPlay = hooks.onPlay;
            actions.onApplyAgain = hooks.onApplyAgain;
            actions.probeUndo = hooks.probeUndo;
            actions.onUndo = hooks.onUndo;
            actions.trackColour = hooks.trackColour;
            actions.melodyClipPresent = hooks.melodyClipPresent;
            actions.onShowMelodyClip = hooks.onShowMelodyClip;
            actions.onListToggled = [session](bool open) { session->listOpen = open; };
            actions.onRate = [session, onRate = std::move(onRate)](int rating, const juce::String& comment) {
                session->rating = rating;
                session->ratingComment = comment;
                if (onRate)
                    onRate(static_cast<PatchRatingUiState>(rating), comment);
            };
            buildCard = std::make_unique<BuildStepsCard>(*session, std::move(actions));
            songCard = buildCard.get();
        }
        songCard->onLayoutChanged = [this] { relayoutList(); };
        addAndMakeVisible(*songCard);
    }

    // A message longer than this many lines is folded behind "Show more".
    static constexpr int kFoldLines = 6;
    static constexpr int kEditorRightEdgeSpace = 2; // juce::TextEditor's own right-edge reserve
    static constexpr int kFoldLinkHeight = 20;
    static constexpr double kFoldAnimMs = 160.0;

    struct TextMetrics {
        int fullHeight = 0;
        int foldedHeight = 0;
        bool foldable = false;
    };

    TextMetrics measureText(int contentWidth) {
        const juce::Font font = textView.getFont();
        TextMetrics m;
        // The editor keeps 2 px free at its right edge, so it wraps at that narrower width; measuring at the full width
        // can count one line fewer than it shows and clip the last one (the closing quote of the built-song line).
        m.fullHeight = AIChatComponent::computeWrappedTextHeight(font, text, contentWidth - kEditorRightEdgeSpace);
        const float lineHeight = font.getHeight();
        const int lines = juce::jmax(1, (int)std::lround((float)(m.fullHeight - 2) / lineHeight));
        m.foldable = lines > kFoldLines;
        m.foldedHeight = (int)std::ceil(lineHeight * (float)kFoldLines);
        return m;
    }

    // Height of the text area now: the folded height, the full height, or between them while the
    // fold animation runs.
    int visibleTextHeight(const TextMetrics& m) const {
        if (!m.foldable)
            return m.fullHeight;
        return m.foldedHeight + (int)std::lround((float)(m.fullHeight - m.foldedHeight) * foldFraction);
    }

    void updateFoldLinkTexts() {
        const juce::String label = unfolded ? "Show less" : "Show more";
        const juce::String tip = unfolded ? "Show less of this message" : "Show the whole message";
        foldLink.setButtonText(label);
        foldLink.setTitle(tip);
        foldLink.setTooltip(tip);
        foldLink.repaint();
    }

    void relayoutList() {
        if (auto* chat = findParentComponentOfClass<AIChatComponent>())
            chat->resized();
        else
            resized();
    }

    void toggleFold() {
        unfolded = !unfolded;
        updateFoldLinkTexts();
        if (onFoldChangedCallback)
            onFoldChangedCallback(unfolded);

        const float from = foldFraction;
        const float to = unfolded ? 1.0f : 0.0f;
        if (isShowing()) {
            // Same 160 ms ease-out as the other short UI motion; each frame re-runs the list's layout,
            // which asks this bubble for its (interpolated) height.
            foldAnim.start(
                vblank, kFoldAnimMs, synth::ui::easeOutCubic,
                [this, from, to](float t) {
                    foldFraction = from + (to - from) * t;
                    relayoutList();
                },
                [this, to] {
                    foldFraction = to;
                    relayoutList();
                });
        } else {
            foldAnim.stop(vblank);
            foldFraction = to;
            relayoutList();
        }
    }

    // 8px-grid outer padding (replaces the old ad hoc reduced(10)/reduced(2) mismatch between
    // paint() and resized() that let the role label overlap the message text).
    static constexpr int kOuterPadding = 8;
    static constexpr int kRoleBandHeight = 16;
    static constexpr int kRoleContentGap = 8;
    static constexpr int kAgentBadgeX = 30; // clear of the role label
    static constexpr int kTopRowHeight = 18;
    static constexpr int kTopRowGap = 4;

    juce::String role;
    juce::String text;
    int responseMs = -1;
    SelectableChatText textView;
    std::unique_ptr<EditPlanCard> planCard;
    std::unique_ptr<SongPlanCard> songPlanCard;
    std::unique_ptr<BuildStepsCard> buildCard;
    SongCardBase* songCard = nullptr;
    std::unique_ptr<AIChatNotice> notice;
    std::int64_t messageId = 0;
    bool cardLit = false;
    std::unique_ptr<synth::ui::ShownFade> litFade_; // the accent edge fading in or out
    std::unique_ptr<juce::Component> topRow;        // a reply's quote line, or an answer's "On top of" row
    std::unique_ptr<CardReplyCorner> corner;
    std::unique_ptr<AiCardDragSource> cardDrag;     // last: it leaves the card before the card goes
    std::unique_ptr<UserEditViews> edit;            // a user message's pencil, version switcher, editor and question
    std::unique_ptr<WordMarkOverlay> markOverlay;   // the quoted words' marks, over the text view
    std::unique_ptr<WordReplySentList> sentList;    // a sent message's replies, above its own words
    std::unique_ptr<juce::Component> selectionLine; // the selection a sent message carried, under its quote line
    std::unique_ptr<synth::ui::Badge> agentBadge;   // "From your agent" on a message an outside agent sent

    std::function<void(bool)> onFoldChangedCallback;
    bool unfolded = false;
    float foldFraction = 0.0f; // 0 folded .. 1 unfolded
    juce::Component textClip;
    synth::ui::TextLinkButton foldLink{"Show more", juce::Justification::centredLeft,
                                       synth::ui::TextLinkRole::Secondary};
    juce::VBlankAnimatorUpdater vblank{this};
    synth::ui::AnimationDriver foldAnim;
};

namespace {
// A banner strip's height while it fades: its natural height scaled by how far the fade has got, never
// below 1 px while it is still on screen (0 means "not there" to the layout below).
int stripHeight(int natural, const synth::ui::FadeVisibility& fade) {
    return juce::jmax(1, juce::roundToInt(static_cast<float>(natural) * fade.progress()));
}
} // namespace

void AIChatComponent::resized() {
    auto b = getLocalBounds().reduced(10);

    // 8px-grid gap used for every row boundary in the bottom-chrome stack below, so the notice strips and the model
    // row sit a consistent distance apart.
    constexpr int kChromeGap = 8;
    // Width every full-row chrome element below renders at — captured once, before any height
    // (only) slicing, since Rectangle::removeFromTop/removeFromBottom never change the width.
    // Needed up front so downgradeStripLabel can measure its OWN (dynamically set, possibly multi-line) text at the
    // width it will actually render into before reserving height for it.
    const int chromeWidth = b.getWidth();

    // Title bar, then the gap that keeps the first message off it.
    titleBar->setBounds(b.removeFromTop(AIChatTitleBar::kHeight));
    b.removeFromTop(kChromeGap);
    // Under it, the row with the "Use Knowledge" switch for this song.
    auto toolsArea = b.removeFromTop(28);
    knowledge_->songSwitch.setBounds(
        toolsArea.removeFromRight(juce::jmin(toolsArea.getWidth(), knowledge_->songSwitch.idealWidth())));
    // Upgrade sits in the empty left half of the same row, so the bottom of the panel keeps every pixel.
    upsellButton->setBounds(toolsArea.removeFromLeft(juce::jmin(toolsArea.getWidth(), upsellButton->getIdealWidth())));

    // Downgrade notice: same zero-height-when-absent contract, reserved only once
    // updateDowngradeStrip() has something true to say (see its doc comment). The height is measured, not guessed:
    // the text embeds a variable-length date, so a fixed height clipped it whenever the sentence wrapped.
    const int downgradeStripHeight =
        downgradeStripLabel.isVisible()
            ? stripHeight(
                  computeWrappedTextHeight(downgradeStripLabel.getFont(), downgradeStripLabel.getText(), chromeWidth),
                  downgradeFade_)
            : 0;
    const int downgradeStripGap = downgradeStripHeight > 0 ? kChromeGap : 0;

    // Input row (40) and, for a local model, its gap and the model row (24), all on the 8px grid. A hosted provider
    // picks the model itself, so there is no row; the debug button keeps one in a debug build.
    const int inputRowHeight = currentInputRowHeight();
    constexpr int kSendRowHeight = 40; // Send, Cancel and the dot keep their size, at the bottom of the row
#ifndef NDEBUG
    const int modelRowHeight = 24;
#else
    const int modelRowHeight = modelPicker.isVisible() ? stripHeight(24, modelFade_) : 0;
#endif
    const int modelRowGap = modelRowHeight > 0 ? kChromeGap : 0;
    const int quoteSlot = wordReplies_->slotHeight(chromeWidth); // the quote and chips above the request box
    auto bottomArea = b.removeFromBottom(inputRowHeight + quoteSlot + modelRowGap + modelRowHeight +
                                         downgradeStripHeight + downgradeStripGap);

    // Bottom row: Input + Send (+ Cancel when waiting + spinner dot)
    auto inputRow = bottomArea.removeFromBottom(inputRowHeight);
    wordReplies_->placeRow(bottomArea.removeFromBottom(quoteSlot));

    // Cancel button occupies the same slot as Send — only one is visible at a time.
    // We size both identically so the layout is stable regardless of visibility.
    auto sendCancelBounds = inputRow.removeFromRight(60);
    sendCancelBounds = sendCancelBounds.removeFromBottom(kSendRowHeight);
    sendButton.setBounds(sendCancelBounds);
    cancelButton.setBounds(sendCancelBounds);

    inputRow.removeFromRight(kChromeGap);

    // Spinner dot: 8×8, vertically centred on the right edge of the input area.
    const int spinnerSize = 8;
    spinnerDot->setBounds(inputRow.removeFromRight(spinnerSize)
                              .removeFromBottom(kSendRowHeight)
                              .withSizeKeepingCentre(spinnerSize, spinnerSize));
    inputRow.removeFromRight(4); // gap between spinner and input field

    selection_->placeInputRow(inputRow);
    // The wrap depends on the width just set: a change of line count lands here without an ease.
    updateInputRowHeight(true);

    // Middle row (above input): Model Picker
    bottomArea.removeFromBottom(modelRowGap);
    auto modelRow = bottomArea.removeFromBottom(modelRowHeight);
    modelPicker.setBounds(modelRow.removeFromLeft(200));
#ifndef NDEBUG
    toggleDebugButton.setBounds(modelRow.removeFromRight(60));
#endif

    if (downgradeStripHeight > 0) {
        bottomArea.removeFromBottom(downgradeStripGap);
        downgradeStripLabel.setBounds(bottomArea.removeFromBottom(downgradeStripHeight));
    }

    b.removeFromBottom(10);

#ifndef NDEBUG
    if (debugConsoleVisible) {
        debugConsole.setBounds(b.removeFromBottom(150));
        b.removeFromBottom(5);
    }
#endif

    viewport.setBounds(b);
    if (emptyState != nullptr)
        emptyState->setBounds(b);

    // Layout message bubbles and loader. Growing the list past the viewport shows the scrollbar and
    // shrinking it hides it, which changes the width the bubbles wrap at, so a second pass runs when
    // the width the first one used is no longer the viewport's.
    for (int pass = 0; pass < 2; ++pass) {
        const int listWidth = viewport.getMaximumVisibleWidth();
        layoutMessageList(listWidth);
        if (viewport.getMaximumVisibleWidth() == listWidth)
            break;
    }
}

void AIChatComponent::layoutMessageList(int listWidth) {
    int y = 0;
    int bubbleIndex = (int)firstBuiltMessage_;
    // A user bubble gets a max width of ~80% of the list and hugs the right edge; an assistant reply runs the full
    // width, so a song card and a long answer have the room they need.
    constexpr float kBubbleWidthFraction = 0.8f;
    const int bubbleWidth = juce::jmin(listWidth, juce::jmax(160, (int)((float)listWidth * kBubbleWidthFraction)));
    for (auto* child : messageList.getChildren()) {
        int h = 0;
        int w = listWidth;
        int x = 0;
        if (auto* bubble = dynamic_cast<MessageBubble*>(child)) {
            // Replies run the full width of the list; only the user's own bubbles keep the gutter.
            w = bubble->isUserRole() ? bubbleWidth : listWidth;
            x = bubble->isUserRole() ? listWidth - w : 0;
            h = bubble->getRequiredHeight(w);
        } else if (child == followUps_.get()) {
            continue; // placed with the reply it belongs to
        } else if (editWatch_->placeNote(child, listWidth, y)) {
            continue;
        } else if (child == waitingSpinner) {
            continue; // sits inside the waiting label's row below
        } else if (dynamic_cast<juce::Label*>(child)) {
            h = 24;
            if (waitingSpinner != nullptr && child == waitingStatusLabel) {
                waitingSpinner->setTopLeftPosition(2, y + (h - waitingSpinner->getHeight()) / 2);
                x = kWaitingDotGutter;
                w -= kWaitingDotGutter;
            }
        }

        if (h > 0) {
            child->setBounds(x, y, w, h);
            y += h + 10;
        }
        if (auto* bubble = dynamic_cast<MessageBubble*>(child)) {
            if (bubbleIndex++ == followUps_->anchor() && followUps_->isVisible()) {
                const int bottom = bubble->getBottom();
                const int top = bottom - bubble->visibleBottomInset() + FollowUpRow::kGapAboveReply;
                const int inset = MessageBubble::kReplyInset;
                const int rowWidth = juce::jmax(40, listWidth - 2 * inset);
                const int rowHeight = followUps_->heightFor(rowWidth);
                const int slot = juce::roundToInt((float)(top + rowHeight - bottom) * followUps_->slotAmount());
                // A leaving row is cut to the slot it still holds, so what follows never slides over it.
                followUps_->setBounds(inset, top, rowWidth, juce::jmax(0, bottom + slot - top));
                y += slot;
            }
        }
    }
    messageList.setSize(listWidth, juce::jmax(viewport.getHeight(), y));
}

AIChatComponent::MessageBubble* AIChatComponent::makeBubbleAt(size_t i) {
    const auto& data = messages[i];
    if (data.song)
        data.song->needsSignIn = needsSignIn();
    return new MessageBubble(
        data, [this, i] { return applyEditPlan(i); },
        AIChatNotice::Actions{[this, n = data.notice] { noticePressed(n, true); },
                              [this, n = data.notice] { noticePressed(n, false); }},
        [this, i](PatchRatingUiState newRating, const juce::String& comment) {
            if (i >= messages.size())
                return;
            auto& msg = messages[i];
            msg.ratingState = newRating;
            msg.ratingComment = comment;
            if (newRating != PatchRatingUiState::None) {
                // The SERVER conversation id (aiService.getConversationId()), not
                // currentLocalConversationId — that's this component's own local-history key,
                // a different identifier the server's ownership check would just 404 on.
                const juce::String serverConversationId = aiService.getConversationId();
                const auto storeRating = newRating == PatchRatingUiState::Up ? PatchFeedbackStore::Rating::Up
                                                                             : PatchFeedbackStore::Rating::Down;

                // Local log: unconditional fallback, regardless of plan/sync outcome.
                patchFeedbackStore.record(msg.planJson, storeRating, comment, serverConversationId,
                                          msg.serverMessageId);

                // Additionally sync to the server, fire-and-forget, ONLY when this
                // turn's assistant message has a server-assigned id (Pro + persistence
                // succeeded when the message was created — see MessageData::serverMessageId)
                // AND the account is still signed-in Pro right now AND a usable access token
                // is available. No retry/queueing/error surface by design.
                if (!msg.serverMessageId.isEmpty() && serverConversationId.isNotEmpty()) {
                    const AccountSnapshot snapshot =
                        accountServicePtr != nullptr ? accountServicePtr->getSnapshot() : AccountSnapshot{};
                    const bool signedIn = accountServicePtr != nullptr && snapshot.state == AccountState::SignedIn;
                    const bool pro = isProPlan(snapshot);
                    const juce::String accessToken =
                        signedIn ? accountServicePtr->accessTokenForRequest() : juce::String();

                    if (signedIn && pro && accessToken.isNotEmpty()) {
                        const juce::String ratingStr = newRating == PatchRatingUiState::Up ? "up" : "down";

                        // Detached background thread, mirrors CloudHistorySource: capture
                        // COPIES only (a small, copyable, stateless AuthClient plus plain
                        // strings), never `this` or any UI state — the thread owns everything
                        // it touches and outlives this callback with no dangling-reference
                        // risk.
                        synth::AuthClient client = testFeedbackHttpPerformer
                                                       ? synth::AuthClient(synth::branding::kApiBaseUrl,
                                                                           "synth-desktop", testFeedbackHttpPerformer)
                                                       : synth::AuthClient(synth::branding::kApiBaseUrl);
                        std::thread([client, accessToken, serverConversationId, messageId = msg.serverMessageId,
                                     ratingStr, comment]() {
                            std::atomic<bool> cancelled{false};
                            client.submitMessageFeedback(accessToken, serverConversationId, messageId, ratingStr,
                                                         comment, cancelled);
                        }).detach();
                    }
                }
            }
        },
        [this, i](bool unfolded) {
            if (i < messages.size())
                messages[i].textUnfolded = unfolded;
        },
        makeSongHooks(i), cardUndoHooks(i), cardReply_->hooksFor(data), wordReplies_->hooksFor(data),
        editVersions_->specFor(data));
}

void AIChatComponent::updateChatDisplay() {
    dropWaitingRow();
    messageList.removeChildComponent(followUps_.get()); // kept across redraws, so it can fade out
    editWatch_->detachNote();
    messageList.deleteAllChildren();

    if (firstBuiltMessage_ > messages.size())
        firstBuiltMessage_ = 0;
    for (size_t i = firstBuiltMessage_; i < messages.size(); ++i)
        messageList.addAndMakeVisible(makeBubbleAt(i));
    messageList.addChildComponent(*followUps_); // after every bubble: a bubble's child index is its message index

    if (isWaitingForResponse && songBuildIndex < 0 && !editWatch_->cardShowsWait()) {
        // The thinking row: a pulsing dot and the elapsed-time line, in the chat itself. The first time a wait starts
        // it fades in; a rebuild during the same wait keeps it showing.
        waitingSpinner = new ThinkingDots();
        waitingSpinner->setComponentID("chatThinkingDot");
        messageList.addAndMakeVisible(waitingSpinner);
        waitingStatusLabel = new juce::Label();
        waitingStatusLabel->setComponentID("chatThinkingLabel");
        messageList.addAndMakeVisible(waitingStatusLabel);
        waitingStatusLabel->setColour(juce::Label::textColourId, synth::ui::chatPaletteFor(*this).mutedText);
        refreshWaitingStatusLabel();
        waitingSpinner->startPulse(vblankUpdater);
        if (!waitingRowShown_) {
            waitingFade_ = std::make_unique<synth::ui::FadeVisibility>(
                std::vector<juce::Component*>{waitingSpinner, waitingStatusLabel});
            waitingSpinner->setVisible(false);
            waitingStatusLabel->setVisible(false);
            waitingFade_->setShown(true);
            waitingRowShown_ = true;
        }
    }
    editWatch_->attachNote();

    updateExportButton();
    updateEmptyState();
    refreshInputHint();
    syncFollowUps();
    resized();
    scrollToBottom();
    cardReply_->syncLit();
}

std::int64_t AIChatComponent::nextMessageId() {
    static std::int64_t last = 0;
    return ++last;
}

AIChatComponent::SongHooks AIChatComponent::makeSongHooks(size_t i) {
    SongHooks hooks;
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    // The card is deleted by the redraw these trigger, so each runs on the next message-loop turn.
    auto later = [safeThis](std::function<void(AIChatComponent&)> action) {
        juce::MessageManager::callAsync([safeThis, action] {
            if (auto* self = safeThis.getComponent())
                action(*self);
        });
    };
    hooks.onBuild = [later, i] { later([i](AIChatComponent& c) { c.buildSongAt(i); }); };
    hooks.onCancelPlan = [later, i] { later([i](AIChatComponent& c) { c.dismissSong(i); }); };
    hooks.onCancelBuild = [later] { later([](AIChatComponent& c) { c.cancelSongBuild(); }); };
    hooks.onApplyAgain = [later, i] { later([i](AIChatComponent& c) { c.applySongAgain(i); }); };
    hooks.probeUndo = cardUndoHooks(i).probe;
    hooks.onUndo = [later, i](bool keepMine) { later([i, keepMine](AIChatComponent& c) { c.undoSong(i, keepMine); }); };
    hooks.onPlay = [safeThis] {
        if (auto* self = safeThis.getComponent(); self != nullptr && self->onPlaySong)
            self->onPlaySong();
    };
    // Track names are unique in a song (the engine refuses a second track of one name), so the name finds the track.
    hooks.trackColour = [safeThis](const juce::String& name) -> std::optional<juce::Colour> {
        const auto* doc = safeThis != nullptr ? safeThis->aiService.getTimelineDoc() : nullptr;
        if (doc == nullptr)
            return std::nullopt;
        const auto& tracks = doc->getTracks();
        for (int row = 0; row < (int)tracks.size(); ++row)
            if (const auto& track = tracks[(size_t)row]; track.name == name)
                return synth::ui::drawnTrackColour(
                    track, row, synth::ui::DrawnMuteStates::read(*doc, nullptr).trackMuted(track.id));
        return std::nullopt;
    };
    // The session is held by the message, not the card, so the closures hold it too and read the open project each
    // time.
    const auto session = i < messages.size() ? messages[i].song : nullptr;
    hooks.melodyClipPresent = [safeThis, session] {
        return session != nullptr && safeThis != nullptr && safeThis->songMelodyClip(*session).isValid();
    };
    hooks.onShowMelodyClip = [safeThis, session] {
        if (session == nullptr || safeThis == nullptr)
            return false;
        const auto clip = safeThis->songMelodyClip(*session);
        if (!clip.isValid() || !safeThis->onShowMelodyClip)
            return false;
        safeThis->onShowMelodyClip(clip);
        return true;
    };
    hooks.onReplan = [later, i](int length, int detail) {
        later([i, length, detail](AIChatComponent& c) { c.replanSong(i, length, detail, {}, {}); });
    };
    // At once, unlike the rest: the card stays, and a second arrow press has to start from the first one's choice.
    hooks.onPlace = [safeThis, i](planplace::Choice choice) {
        if (auto* self = safeThis.getComponent())
            self->placing_->pickSong(i, choice);
    };
    return hooks;
}

bool AIChatComponent::refreshSongBubble(size_t index) {
    if (index >= messages.size() || !messages[index].song)
        return false;
    auto* bubble = bubbleForMessage(index);
    if (bubble == nullptr)
        return false;
    const auto phase = messages[index].song->phase;
    const bool planning = phase == SongSession::Phase::ready || phase == SongSession::Phase::replanning ||
                          phase == SongSession::Phase::dismissed;
    // The card showing is of the other kind (the phase moved on): rebuild the list so the right one takes its place.
    if (bubble->getSongCard() == nullptr || bubble->showsPlanCard() != planning) {
        updateChatDisplay();
        return true;
    }
    bubble->refreshSong();
    refreshInputHint();
    resized();
    return true;
}

// The plan card of message `index` follows `phase`; with none, it learns its snapshots are gone.
void AIChatComponent::setPlanCardPhase(size_t index, std::optional<CardPhase> phase) {
    auto* bubble = bubbleForMessage(index);
    if (bubble == nullptr || bubble->getPlanCard() == nullptr)
        return;
    if (phase.has_value())
        bubble->getPlanCard()->setPhase(*phase, true);
    else
        bubble->getPlanCard()->snapshotsDropped();
}

bool AIChatComponent::hasEditPlanCardForTesting(size_t index) const {
    auto* bubble = bubbleForMessage(index);
    return bubble != nullptr && bubble->hasEditPlanCard();
}

juce::Component* AIChatComponent::getSongCardForTesting(size_t index) const {
    if (index >= messages.size())
        return nullptr;
    auto* bubble = bubbleForMessage(index);
    return bubble != nullptr ? bubble->getSongCard() : nullptr;
}

juce::Component* AIChatComponent::bubbleComponent(size_t index) const { return bubbleForMessage(index); }

AIChatComponent::MessageBubble* AIChatComponent::bubbleForMessage(size_t index) const {
    if (index < firstBuiltMessage_ || index >= messages.size())
        return nullptr;
    return dynamic_cast<MessageBubble*>(messageList.getChildComponent((int)(index - firstBuiltMessage_)));
}

int AIChatComponent::getBuiltBubbleCountForTesting() const {
    int count = 0;
    for (auto* child : messageList.getChildren())
        if (dynamic_cast<MessageBubble*>(child) != nullptr)
            ++count;
    return count;
}

void AIChatComponent::showOnlyNewestMessages() {
    firstBuiltMessage_ = messages.size() > kTailBubbles ? messages.size() - kTailBubbles : 0;
}

// The view is at the top of a window that has older messages above it: build the next chunk there.
void AIChatComponent::maybeLoadOlderMessages() {
    if (firstBuiltMessage_ == 0 || viewport.getViewPositionY() > 0 || messageList.getHeight() <= viewport.getHeight())
        return;
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    // The move that got here is still inside a layout or a scroll: build on the next message-loop turn, and only if
    // the view is still at the top then (a restore lays out at the top before it scrolls to the bottom).
    juce::MessageManager::callAsync([safeThis] {
        auto* self = safeThis.getComponent();
        if (self != nullptr && self->firstBuiltMessage_ > 0 && self->viewport.getViewPositionY() <= 0 &&
            self->messageList.getHeight() > self->viewport.getHeight())
            self->loadOlderMessages();
    });
}

void AIChatComponent::loadOlderMessages() {
    if (firstBuiltMessage_ == 0)
        return;
    const size_t newFirst = firstBuiltMessage_ > kOlderChunk ? firstBuiltMessage_ - kOlderChunk : 0;
    const int heightBefore = messageList.getHeight();
    const int topBefore = viewport.getViewPositionY();
    // Each older bubble goes to the back of the child order, in message order, so the list still reads oldest first.
    int slot = 0;
    for (size_t i = newFirst; i < firstBuiltMessage_; ++i)
        messageList.addAndMakeVisible(makeBubbleAt(i), slot++);
    firstBuiltMessage_ = newFirst;
    resized();
    // What the user was looking at stays put: the view moves down by exactly the height that was added above it.
    viewport.setViewPosition(0, topBefore + messageList.getHeight() - heightBefore);
}

void AIChatComponent::scrollToBottom() { viewport.setViewPosition(0, messageList.getHeight()); }

} // namespace synth
