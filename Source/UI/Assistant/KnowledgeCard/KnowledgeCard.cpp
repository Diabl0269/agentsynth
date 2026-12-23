#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

using knowledge::Note;
using knowledge::Reach;

namespace {
constexpr int kPad = 14;
constexpr int kTitleHeight = 24;
constexpr int kSubtitleHeight = 32;
constexpr int kGap = 8;
constexpr int kAddHeight = 28;
constexpr int kSummaryHeight = 46; // three lines: the longest wording, with the reasons and the first-8 parts
constexpr int kImportWidth = 72;
constexpr double kRevealMs = 200.0;
constexpr int kAddChipWidth = 96;
constexpr int kAddButtonWidth = 64;
constexpr int kMasterHeight = 24;

const char* addReachWord(Reach r) { return r == Reach::Everywhere ? "Everywhere" : "This song"; }
} // namespace

// The Add button: a plus and the word, in the accent when there is text to add.
class KnowledgeCard::AddButton final : public juce::Button {
public:
    AddButton()
        : juce::Button("Add") {
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        setTitle("Add note");
        setComponentID("knowledgeAdd");
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto& c = synth::theme::themeOf(*this).colors;
        auto box = getLocalBounds().toFloat().reduced(1.0f);
        const float alpha = isEnabled() ? 1.0f : 0.45f;
        const auto fill = c.accent.withAlpha((down ? 0.38f : highlighted ? 0.30f : 0.20f) * alpha);
        g.setColour(fill);
        g.fillRoundedRectangle(box, 6.0f);
        g.setColour(c.accent.withAlpha(0.75f * alpha));
        g.drawRoundedRectangle(box, 6.0f, 1.0f);
        auto inner = box.reduced(8.0f, 0.0f);
        paintPlusGlyph(g, inner.removeFromLeft(14.0f).withSizeKeepingCentre(14.0f, 14.0f),
                       c.textPrimary.withAlpha(alpha));
        inner.removeFromLeft(3.0f);
        g.setColour(c.textPrimary.withAlpha(alpha));
        g.setFont(synth::theme::AppLookAndFeel::uiFont(12.5f));
        g.drawText("Add", inner, juce::Justification::centredLeft, false);
        paintFocusRing(g, getLocalBounds().toFloat().reduced(0.5f), *this, 6.0f);
    }
};

KnowledgeCard::KnowledgeCard(KnowledgeStore& store)
    : store_(store)
    , addButton_(std::make_unique<AddButton>()) {
    setComponentID("knowledgeCard");
    setTitle("Knowledge");
    setWantsKeyboardFocus(false);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);

    title_.setInterceptsMouseClicks(false, false);
    title_.setFont(synth::theme::AppLookAndFeel::uiFont(15.0f));
    addAndMakeVisible(title_);

    master_.setLabel("Use my Knowledge", KnowledgeSwitch::LabelSide::Left);
    master_.setComponentID("knowledgeMaster");
    master_.setTitle("Use my Knowledge");
    master_.setTooltip("Off sends no notes from any song. The list stays.");
    master_.setIsTabStop(true);
    master_.setOn(store_.masterOn(), false);
    master_.onClick = [this] { store_.setMasterOn(master_.getToggleState()); };
    addAndMakeVisible(master_);

    subtitle_.setText("Short notes the assistant reads with each request. Only you see and edit them.",
                      juce::dontSendNotification);
    subtitle_.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f));
    subtitle_.setInterceptsMouseClicks(false, false);
    subtitle_.setMinimumHorizontalScale(1.0f);
    addAndMakeVisible(subtitle_);

    search_.setComponentID("knowledgeSearch");
    search_.setTitle("Search notes");
    search_.setPlaceholder("Search notes...");
    search_.setSearchTooltip("Find a note by its words");
    search_.onTextChange = [this] { refresh(false); };
    search_.onEscapeKey = [this] { closeHostingWindow(*this); };
    addAndMakeVisible(search_);

    importButton_.setComponentID("knowledgeImport");
    importButton_.setTitle("Import notes");
    importButton_.setTooltip("Add notes from a file: a small .json list of notes, each with an optional reason");
    importButton_.setWantsKeyboardFocus(true);
    importButton_.setMouseClickGrabsKeyboardFocus(false);
    importButton_.onClick = [this] {
        if (onImport)
            onImport();
    };
    addAndMakeVisible(importButton_);

    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setWantsKeyboardFocus(false);
    viewport_.setComponentID("knowledgeList");
    viewport_.setTitle("Notes");
    addAndMakeVisible(viewport_);

    emptyMessage_.setJustificationType(juce::Justification::centred);
    emptyMessage_.setFont(synth::theme::AppLookAndFeel::uiFont(12.5f));
    emptyMessage_.setInterceptsMouseClicks(false, false);
    emptyMessage_.setMinimumHorizontalScale(1.0f);
    addChildComponent(emptyMessage_); // over the list, not in it: it fades while the first row grows in under it

    // The same keys as the row's editor: Enter is a new line, Cmd+Enter adds the note. The field grows with its lines.
    addField_.setTextToShowWhenEmpty("Add a note...", juce::Colours::grey);
    addField_.setComponentID("knowledgeAddField");
    addField_.setTitle("New note");
    addField_.setTooltip("Write one short note, up to 120 characters. Enter is a new line, " +
                         NoteTextEditor::saveKeyText() + " adds it.");
    addField_.onSave = [this] { addNote(); };
    addField_.onEscapeKey = [this] { closeHostingWindow(*this); };
    addField_.onTextChange = [this] { addTextChanged(); };
    addGlide_.snapTo(kAddHeight);
    addGlide_.onFrame = [this] { resized(); };
    addAndMakeVisible(addField_);

    reachChip_.setButtonText(addReachWord(addReach_));
    reachChip_.setComponentID("knowledgeAddReach");
    reachChip_.setTitle(juce::String("Applies to: ") + addReachWord(addReach_));
    reachChip_.setTooltip("Where the new note applies: every song, or only this one");
    reachChip_.setWantsKeyboardFocus(true);
    reachChip_.setMouseClickGrabsKeyboardFocus(false);
    reachChip_.onClick = [this] {
        addReach_ = addReach_ == Reach::Everywhere ? Reach::ThisSong : Reach::Everywhere;
        reachChip_.setButtonText(addReachWord(addReach_));
        reachChip_.setTitle(juce::String("Applies to: ") + addReachWord(addReach_));
    };
    addAndMakeVisible(reachChip_);

    addButton_->setTooltip("Add the note to the list (" + NoteTextEditor::saveKeyText() + ")");
    addButton_->onClick = [this] { addNote(); };
    addAndMakeVisible(*addButton_);

    summary_.setFont(synth::theme::AppLookAndFeel::uiFont(11.5f));
    summary_.setInterceptsMouseClicks(false, false);
    summary_.setMinimumHorizontalScale(1.0f);
    summary_.setComponentID("knowledgeSummary");
    addAndMakeVisible(summary_);
    toast_.setComponentID("knowledgeToast");
    addChildComponent(toast_);

    setSize(kWidth, kPad * 2 + kTitleHeight + 4 + kSubtitleHeight + kGap + SearchPillField::kHeight + kGap +
                        kVisibleRows * KnowledgeCardRow::kHeight + kGap + kAddHeight + kGap + kSummaryHeight);
    applyTheme();
    store_.addChangeListener(this);
    refresh();
    syncRoving();
}

KnowledgeCard::~KnowledgeCard() {
    store_.removeChangeListener(this);
    if (motion_ != nullptr)
        motion_->finishNow();
}

KnowledgeCardRow* KnowledgeCard::rowForIdForTest(const juce::String& id) {
    for (auto* row : rows_)
        if (row->noteId() == id)
            return row;
    return nullptr;
}

void KnowledgeCard::applyTheme() {
    const auto& c = synth::theme::themeOf(*this).colors;
    title_.setColour(juce::Label::textColourId, c.textPrimary);
    subtitle_.setColour(juce::Label::textColourId, c.textMuted);
    summary_.setColour(juce::Label::textColourId, c.textMuted);
    emptyMessage_.setColour(juce::Label::textColourId, c.textMuted);
    addField_.setColour(juce::TextEditor::textColourId, c.textPrimary);
    addField_.setColour(juce::TextEditor::backgroundColourId, c.bg1);
    addField_.setColour(juce::TextEditor::outlineColourId, c.border);
    addField_.setColour(juce::TextEditor::focusedOutlineColourId, c.accent);
    addField_.setColour(juce::CaretComponent::caretColourId, c.accent);
    addField_.applyColourToAllText(c.textPrimary);
    addField_.setTextToShowWhenEmpty("Add a note...", c.textMuted);
}

void KnowledgeCard::lookAndFeelChanged() { applyTheme(); }
void KnowledgeCard::parentHierarchyChanged() { applyTheme(); }

void KnowledgeCard::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    // A theme's surface can be translucent; the card sits over the panel, so it first covers it with the opaque window
    // colour.
    g.setColour(synth::theme::windowBackgroundFor(theme));
    g.fillRoundedRectangle(bounds, theme.metrics.cornerRadius);
    g.setColour(theme.colors.surface);
    g.fillRoundedRectangle(bounds, theme.metrics.cornerRadius);
    g.setColour(theme.colors.border);
    g.drawRoundedRectangle(bounds, theme.metrics.cornerRadius, 1.0f);
}

void KnowledgeCard::resized() {
    auto area = getLocalBounds().reduced(kPad);
    auto head = area.removeFromTop(kTitleHeight);
    master_.setBounds(
        head.removeFromRight(master_.idealWidth()).withSizeKeepingCentre(master_.idealWidth(), kMasterHeight));
    head.removeFromRight(8);
    title_.setBounds(head);
    area.removeFromTop(4);
    subtitle_.setBounds(area.removeFromTop(kSubtitleHeight));
    area.removeFromTop(kGap);
    auto searchRow = area.removeFromTop(SearchPillField::kHeight);
    importButton_.setBounds(searchRow.removeFromRight(kImportWidth));
    searchRow.removeFromRight(6);
    search_.setBounds(searchRow);
    area.removeFromTop(kGap);
    summary_.setBounds(area.removeFromBottom(kSummaryHeight));
    area.removeFromBottom(kGap);
    auto add = area.removeFromBottom(juce::jmax(kAddHeight, addGlide_.value()));
    area.removeFromBottom(kGap);
    // The buttons sit at the field's foot, so they stay put while it grows upward.
    addButton_->setBounds(add.removeFromRight(kAddButtonWidth).removeFromBottom(kAddHeight));
    add.removeFromRight(6);
    reachChip_.setBounds(add.removeFromRight(kAddChipWidth).removeFromBottom(kAddHeight));
    add.removeFromRight(6);
    addField_.setBounds(add);
    viewport_.setBounds(area);
    toast_.placeIn(area.expanded(kPad, 0));
    layoutRows();
}

void KnowledgeCard::layoutRows() {
    if (layingOut_)
        return;
    const juce::ScopedValueSetter<bool> guard(layingOut_, true);
    int width = 0;
    // The scrollbar comes or goes with the list's height and takes its width from the rows, so that needs a second
    // pass.
    for (int pass = 0; pass < 2 && width != viewport_.getMaximumVisibleWidth(); ++pass) {
        width = viewport_.getMaximumVisibleWidth();
        int y = 0;
        for (auto* row : rows_) {
            row->layoutAt(width, true);
            row->setBounds(0, y, width, row->currentHeight());
            y += row->getHeight();
        }
        content_.setSize(width, std::max(y, viewport_.getHeight()));
    }
    emptyMessage_.setBounds(viewport_.getX(), viewport_.getY(), width,
                            std::min(viewport_.getHeight(), 3 * KnowledgeCardRow::kHeight));
}

// A row's height moved a step (its editor opened, grew a line, or its text changed): the rows below follow, and a row
// being edited stays in view.
void KnowledgeCard::rowHeightMoved(KnowledgeCardRow& row) {
    layoutRows();
    if (!row.isEditing())
        return;
    const auto bounds = row.getBounds();
    viewport_.setViewPosition(viewport_.getViewPositionX(), juce::jlimit(bounds.getBottom() - viewport_.getHeight(),
                                                                         bounds.getY(), viewport_.getViewPositionY()));
}

// The add field grows (and shrinks) with its lines, one to four; the list above gives up the same height.
void KnowledgeCard::addTextChanged() {
    refreshAddState();
    const int lines = NoteTextEditor::linesFor(addField_.getText(), addField_.getWidth());
    addGlide_.glideTo(kAddHeight +
                      (juce::jlimit(1, NoteTextEditor::kMaxLines, lines) - 1) * NoteTextEditor::lineHeight());
}

void KnowledgeCard::finishGlidesForTest() {
    addGlide_.finishForTest();
    for (auto* row : rows_)
        row->finishHeightForTest();
}

bool KnowledgeCard::matchesSearch(const Note& note) const {
    const auto query = search_.getText().trim();
    return query.isEmpty() || note.text.containsIgnoreCase(query) || note.why.containsIgnoreCase(query);
}

// Where the rows stand in the view now (a row scrolled off the top starts below zero).
std::vector<ExitEnterListRow> KnowledgeCard::rowRects() const {
    std::vector<ExitEnterListRow> out;
    float y = -(float)viewport_.getViewPositionY();
    for (auto* row : rows_) {
        out.push_back({row->noteId(), y, (float)row->getHeight()});
        y += (float)row->getHeight();
    }
    return out;
}

bool KnowledgeCard::canAnimateRows() const {
    return (FadeVisibility::canAnimateIn(this) || motionForced_) && !animationsOff() &&
           !viewport_.getBounds().isEmpty();
}

// The list as it looks now, without the empty message: that one fades by itself above the moving rows.
juce::Image KnowledgeCard::listPicture(float& scaleOut) {
    const float alpha = emptyMessage_.getAlpha();
    const bool toastUp = toast_.isVisible();
    emptyMessage_.setAlpha(0.0f);
    toast_.setVisible(false);
    auto picture = ExitEnterListMotion::pictureOf(*this, viewport_.getBounds(), scaleOut);
    toast_.setVisible(toastUp);
    emptyMessage_.setAlpha(alpha);
    return picture;
}

// Brings the card up to date with the store: rows come and go to match the notes the search lets through, the
// switches and the last line follow the state. A row that is added or removed alone glides (the shared list motion).
void KnowledgeCard::refresh(bool allowMotion) {
    const auto& notes = store_.notes();
    std::vector<const Note*> wanted;
    for (const auto& n : notes)
        if (matchesSearch(n))
            wanted.push_back(&n);

    std::vector<juce::String> ids;
    for (const auto& n : notes)
        ids.push_back(n.id);
    const bool notesChanged = arrivals_.observe(ids, store_.isRestoring());

    std::vector<juce::String> startKeys;
    for (auto* row : rows_)
        startKeys.push_back(row->noteId());
    // The picture of the list before the change: the rows below have not been touched yet.
    juce::Image beforePicture;
    float beforeScale = 1.0f;
    const auto beforeRows = rowRects();
    const bool motionPossible = allowMotion && canAnimateRows();
    if (motionPossible) {
        if (motion_ != nullptr)
            motion_->finishNow(); // the picture is of the list, not of a movement still running over it
        beforePicture = listPicture(beforeScale);
    }
    const int focusedIndex = [&] {
        for (int i = 0; i < rows_.size(); ++i)
            if (rows_[i]->hasKeyboardFocus(true))
                return i;
        return -1;
    }();

    // Rows whose note is gone leave the list now and are deleted a turn later (a button of theirs may be running).
    std::vector<KnowledgeCardRow*> gone;
    for (int i = rows_.size(); --i >= 0;) {
        const bool kept =
            std::any_of(wanted.begin(), wanted.end(), [&](const Note* n) { return n->id == rows_[i]->noteId(); });
        if (!kept) {
            auto* row = rows_.removeAndReturn(i);
            content_.removeChildComponent(row);
            gone.push_back(row);
        }
    }
    if (!gone.empty())
        juce::MessageManager::callAsync([gone] {
            for (auto* row : gone)
                delete row;
        });

    // The rest, in list order: reuse a row that already shows the note, make one for a new note.
    juce::OwnedArray<KnowledgeCardRow> ordered;
    for (const Note* note : wanted) {
        KnowledgeCardRow* row = nullptr;
        for (int i = 0; i < rows_.size(); ++i)
            if (rows_[i]->noteId() == note->id) {
                row = rows_.removeAndReturn(i);
                row->bind(*note, true);
                break;
            }
        if (row == nullptr) {
            row = new KnowledgeCardRow(store_, note->id);
            row->onStep = [this](const KnowledgeCardRow& from, int dir) { stepRow(from, dir); };
            row->onCloseCard = [this] { closeHostingWindow(*this); };
            row->onHeightFrame = [this](KnowledgeCardRow& r) { rowHeightMoved(r); };
            row->onFocused = [this](KnowledgeCardRow& r) {
                activeId_ = r.noteId();
                syncRoving();
            };
            content_.addAndMakeVisible(row);
            row->bind(*note, false);
        }
        ordered.add(row);
    }
    rows_.swapWith(ordered);

    layoutRows();
    master_.setOn(store_.masterOn(), true);
    summary_.setText(knowledge::summaryLine(store_.state()), juce::dontSendNotification);
    summary_.setTooltip(juce::String());
    if (rows_.isEmpty()) {
        emptyMessage_.setText(notes.empty()
                                  ? "No notes yet. Write one below and the assistant will read it with each request."
                                  : "No notes match your search.",
                              juce::dontSendNotification);
    }
    if (allowMotion)
        emptyFade_.setShown(rows_.isEmpty());
    else
        emptyFade_.snapTo(rows_.isEmpty());
    if (std::none_of(rows_.begin(), rows_.end(), [this](KnowledgeCardRow* r) { return r->noteId() == activeId_; }))
        activeId_ = rows_.isEmpty() ? juce::String() : rows_[0]->noteId();
    syncRoving();
    refreshAddState();

    if (focusedIndex >= 0 &&
        std::none_of(rows_.begin(), rows_.end(), [&](KnowledgeCardRow* r) { return r->hasKeyboardFocus(true); }))
        focusAfterRemoval(focusedIndex);

    if (motionPossible && !beforePicture.isNull())
        playRowMotion(beforePicture, beforeScale, beforeRows, startKeys, notesChanged);
}

void KnowledgeCard::playRowMotion(juce::Image before, float beforeScale,
                                  const std::vector<ExitEnterListRow>& beforeRows,
                                  const std::vector<juce::String>& startKeys, bool notesChanged) {
    if (motion_ == nullptr)
        motion_ = std::make_unique<ExitEnterListMotion>(*this);
    motion_->finishNow();
    const auto after = rowRects();
    std::vector<juce::String> added, removed;
    for (const auto& row : after)
        if (std::find(startKeys.begin(), startKeys.end(), row.key) == startKeys.end())
            added.push_back(row.key);
    for (const auto& key : startKeys)
        if (std::none_of(after.begin(), after.end(), [&](const ExitEnterListRow& r) { return r.key == key; }))
            removed.push_back(key);
    if (added.empty() == removed.empty())
        return; // nothing came or went, or both did: it lands at once

    const auto area = viewport_.getBounds();
    const auto& colours = synth::theme::themeOf(*this).colors;
    ExitEnterListMotion::Job job;
    job.axis = ListAxis::Vertical;
    job.area = area;
    job.background = colours.surface;
    job.accent = colours.accent;
    const float extent = (float)area.getHeight();
    if (!removed.empty()) {
        job.picture = std::move(before);
        job.pictureScale = beforeScale;
        job.items = ExitEnterListPlan::forRemoval(beforeRows, after, extent);
    } else {
        job.picture = listPicture(job.pictureScale);
        job.items = ExitEnterListPlan::forInsertion(after, added, extent);
        job.otherPicture = std::move(before); // a note pushed out of view slides out of it
        job.otherRows = beforeRows;
    }
    if (notesChanged) // a search that shows or hides rows is no add
        ExitEnterListPlan::moveWithSpace(job.items, arrivals_.newKeys());
    motion_->start(std::move(job));
    emptyMessage_.toFront(false);
    toast_.toFront(false);
}

// Brings a row that is cut off or out of view into it, gliding there. An imported set goes to the top: more of it
// shows, and the toast at the list's foot does not cover its first note.
void KnowledgeCard::revealRow(const juce::String& id, bool atTop) {
    auto* row = rowForIdForTest(id);
    if (row == nullptr)
        return;
    const int from = viewport_.getViewPositionY();
    const int lowest = std::max(0, content_.getHeight() - viewport_.getHeight());
    const int to =
        atTop ? std::min(row->getY(), lowest)
              : juce::jlimit(std::min(row->getY(), row->getBottom() - viewport_.getHeight()), row->getY(), from);
    if (to == from)
        return;
    if (motion_ != nullptr)
        motion_->finishNow(); // its picture stands still while the list scrolls
    // The list stands on whole pixels; the glide keeps the exact place, or a rounded frame reads as the end of the
    // list.
    const auto at = std::make_shared<double>((double)from);
    const auto read = [this, at](int axis) {
        const int y = viewport_.getViewPositionY();
        return axis != 1 ? 0.0 : juce::roundToInt(*at) == y ? *at : (double)y;
    };
    const auto scroll = [this, at](int axis, double delta) {
        if (axis != 1)
            return;
        *at += delta;
        viewport_.setViewPosition(0, juce::roundToInt(*at));
    };
    if (prefersReducedMotion() || animationsOff() ||
        !scrollFly_.flyBy(*this, 0.0, (double)(to - from), kRevealMs, read, scroll))
        viewport_.setViewPosition(0, to);
}

// One list stop at a time takes Tab: the row last used.
void KnowledgeCard::syncRoving() {
    for (auto* row : rows_)
        row->setWantsKeyboardFocus(row->noteId() == activeId_);
}

void KnowledgeCard::stepRow(const KnowledgeCardRow& from, int direction) {
    int index = -1;
    for (int i = 0; i < rows_.size(); ++i)
        if (rows_[i] == &from)
            index = i;
    const int next = index + direction;
    if (index < 0 || next < 0 || next >= rows_.size())
        return;
    auto* row = rows_[next];
    activeId_ = row->noteId();
    syncRoving();
    row->grabKeyboardFocus();
    const auto rowBounds = row->getBounds();
    viewport_.setViewPosition(
        viewport_.getViewPositionX(),
        juce::jlimit(rowBounds.getBottom() - viewport_.getHeight(), rowBounds.getY(), viewport_.getViewPositionY()));
}

// A row that held the focus went away (Delete): the focus moves to the note now at its place, else the one above, else
// the add field.
void KnowledgeCard::focusAfterRemoval(int removedIndex) {
    if (rows_.isEmpty()) {
        addField_.grabKeyboardFocus();
        return;
    }
    auto* row = rows_[std::min(removedIndex, rows_.size() - 1)];
    activeId_ = row->noteId();
    syncRoving();
    row->grabKeyboardFocus();
}

void KnowledgeCard::refreshAddState() {
    addButton_->setEnabled(knowledge::cleanNoteText(addField_.getText()).isNotEmpty());
}

void KnowledgeCard::addNote() {
    const auto text = knowledge::cleanNoteText(addField_.getText());
    if (text.isEmpty())
        return;
    search_.setText({}, false); // a note you add shows, whatever the search was
    const auto id = store_.addNote(text, addReach_);
    addField_.clear();
    addTextChanged();
    revealRow(id, false);
}

void KnowledgeCard::showImportOutcome(const KnowledgeImportOutcome& outcome) {
    const bool added = !outcome.addedIds.isEmpty();
    if (added) {
        if (search_.getText().isNotEmpty()) { // a note you import shows, whatever the search was
            search_.setText({}, false);
            refresh();
        }
        if (auto* row = rowForIdForTest(outcome.addedIds[0])) {
            activeId_ = row->noteId();
            syncRoving();
            row->grabKeyboardFocus();
            revealRow(row->noteId(), true);
        }
    }
    toast_.show(outcome.message, added ? "Undo" : juce::String(),
                added ? [this] { store_.undoLastEdit(); } : std::function<void()>(),
                added ? "Take the imported notes out again" : juce::String(),
                outcome.warning ? ToastComponent::Severity::warning : ToastComponent::Severity::info);
}

juce::Button& KnowledgeCard::addButtonForTest() noexcept { return *addButton_; }

void KnowledgeCard::focusFirstControl() { master_.grabKeyboardFocus(); }

bool KnowledgeCard::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey)
        return closeHostingWindow(*this);
    return false;
}

} // namespace synth::ui
