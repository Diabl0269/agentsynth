// CardLayoutAddPanel.cpp -- the Add control panel's search, rows, keys and screen-reader wiring.
// docs/layout/module-card-layout.md#editing-a-layout.
#include "CardLayoutAddPanel.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/Layout/ViewportWidth.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr int kPad = 10;
constexpr int kSearchH = SearchPillField::kHeight;
constexpr int kLineH = 16;
constexpr int kHeaderH = 20;
constexpr int kGap = 6;
constexpr int kFocusTries = 60;
constexpr int kPinnedTop = -1; ///< rowTops_ entry of a row that stands under the list, not in it.

void styleLine(juce::Label& label) {
    label.setFont(juce::Font(juce::FontOptions(12.0f)));
    label.setInterceptsMouseClicks(false, false);
    label.setAccessible(false);
}

} // namespace

CardLayoutAddPanel::CardLayoutAddPanel()
    : search_(std::make_unique<SearchPillField>()) {
    setTitle("Add control");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    search_->setTitle("Search hidden controls");
    search_->setSearchTooltip("Type to find a hidden control. Up and Down choose, Return adds it, Escape closes");
    search_->setPlaceholder("Search");
    search_->onTextChange = [this] {
        query_ = search_->getText();
        rebuildRows({});
    };
    search_->onNavigationKey = [this](const juce::KeyPress& key) { return handleNavigationKey(key); };
    addAndMakeVisible(*search_);
    for (auto* line : {&count_, &hint_}) {
        styleLine(*line);
        addAndMakeVisible(*line);
    }
    viewport_.setTitle("Hidden controls");
    viewport_.setViewedComponent(&list_, false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);
    lookAndFeelChanged();
}

void CardLayoutAddPanel::lookAndFeelChanged() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto* line : {&count_, &hint_})
        line->setColour(juce::Label::textColourId, colours.textMuted);
}

void CardLayoutAddPanel::setControls(std::vector<AddableControl> controls) {
    all_ = std::move(controls);
    rebuildRows(chosen_ >= 0 && chosen_ < rows_.size() ? rows_[chosen_]->getControl().paramId : juce::String());
}

void CardLayoutAddPanel::setQueryForTest(const juce::String& query) {
    search_->setText(query, false); // the editor reports a typed change a message later; a test cannot wait for it
    query_ = query;
    rebuildRows({});
}

void CardLayoutAddPanel::setGroupedByModule() {
    grouped_ = true;
    search_->setTitle("Search controls");
    search_->setSearchTooltip("Type to find a control or a module. Up and Down choose, Return adds it, Escape closes");
    viewport_.setTitle("Controls");
    hint_.setText("Click to add", juce::dontSendNotification);
}

juce::StringArray CardLayoutAddPanel::getHeaderTextsForTest() const {
    juce::StringArray texts;
    for (auto* header : headers_)
        texts.add(header->getText());
    return texts;
}

CardLayoutAddRow* CardLayoutAddPanel::getRowForTest(const juce::String& paramId) const {
    for (auto* row : rows_)
        if (row->getControl().paramId == paramId)
            return row;
    return nullptr;
}

juce::StringArray CardLayoutAddPanel::getRowNamesForTest() const {
    juce::StringArray names;
    for (auto* row : rows_)
        names.add(row->getControl().name);
    return names;
}

// One row per match (grouped rows under their module's name); the row that was chosen keeps the choice, else the first
// is chosen.
void CardLayoutAddPanel::rebuildRows(const juce::String& keepChosen) {
    rows_.clear();
    headers_.clear();
    const auto matches = matchingControls(all_, query_);
    for (const auto& control : matches) {
        auto* row = rows_.add(new CardLayoutAddRow(control));
        row->setQuery(query_);
        const auto id = control.paramId;
        if (grouped_) {
            const auto place = juce::String(rows_.size()) + " of " + juce::String((int)matches.size());
            row->setTitle(control.group.isEmpty() ? control.name + ", " + place
                                                  : control.name + ", " + control.group + ", " + place);
            // The new-knob row's name is a button label ("+ New ..."), which does not fit inside "Add ... to the face".
            const auto add = control.alwaysListed ? juce::String("Add a new knob of your own to the face")
                                                  : "Add " + control.name + " to the face";
            row->setTooltip(control.enabled ? add : control.name);
            row->setEnabled(control.enabled);
        }
        // A pick or a drop rebuilds the rows, this one's callbacks with them: the id goes out as a copy.
        row->onPick = [this, id] {
            if (onPick)
                onPick(juce::String(id));
        };
        row->onPress = [this, row] { choose(rows_.indexOf(row)); };
        row->onDrag = [this, id](CardLayoutAddRow::DragPhase phase, juce::Point<int> at) {
            if (onDrag)
                onDrag(juce::String(id), phase, at);
        };
        // An always-listed row stands under the list, so it never scrolls out of reach.
        (control.alwaysListed ? static_cast<juce::Component&>(*this) : list_).addAndMakeVisible(row);
    }
    int listed = 0, shown = 0;
    for (const auto& control : all_)
        listed += control.enabled && !control.alwaysListed ? 1 : 0;
    for (const auto& control : matches)
        shown += control.enabled && !control.alwaysListed ? 1 : 0;
    count_.setText(addCountText(shown, listed, query_, grouped_ ? "control" : "hidden control"),
                   juce::dontSendNotification);
    setSize(kWidth, arrange());
    int chosen = rows_.isEmpty() ? -1 : 0;
    for (int i = 0; i < rows_.size(); ++i)
        if (rows_[i]->getControl().paramId == keepChosen)
            chosen = i;
    chosen_ = -1;
    choose(chosen);
}

// Up and Down walk the rows, Return adds the chosen one, Escape closes. Everything else is typing.
bool CardLayoutAddPanel::handleNavigationKey(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        if (onRequestClose)
            onRequestClose();
        return true;
    }
    if (key == juce::KeyPress::returnKey) {
        pickChosen();
        return true;
    }
    const int step = key == juce::KeyPress::downKey ? 1 : key == juce::KeyPress::upKey ? -1 : 0;
    if (step == 0 || rows_.isEmpty())
        return step != 0;
    choose(juce::jlimit(0, rows_.size() - 1, chosen_ + step));
    return true;
}

void CardLayoutAddPanel::pickChosen() {
    if (chosen_ >= 0 && chosen_ < rows_.size() && rows_[chosen_]->isEnabled() && onPick)
        onPick(juce::String(rows_[chosen_]->getControl().paramId));
}

// Scrolls the chosen row into view and tells a screen reader which one it is.
void CardLayoutAddPanel::choose(int index) {
    if (index == chosen_)
        return;
    chosen_ = index;
    for (int i = 0; i < rows_.size(); ++i)
        rows_[i]->setSelected(i == chosen_);
    if (chosen_ < 0)
        return;
    const int top = rowTops_[(size_t)chosen_];
    if (top == kPinnedTop) {
        announceChosen();
        return;
    }
    const int view = viewport_.getViewPositionY();
    if (top < view)
        viewport_.setViewPosition(0, top);
    else if (top + CardLayoutAddRow::kHeight > view + viewport_.getHeight())
        viewport_.setViewPosition(0, top + CardLayoutAddRow::kHeight - viewport_.getHeight());
    announceChosen();
}

void CardLayoutAddPanel::announceChosen() {
    const auto spoken = grouped_ ? rows_[chosen_]->getTitle()
                                 : rows_[chosen_]->getControl().name + ", " + juce::String(chosen_ + 1) + " of " +
                                       juce::String(rows_.size());
    juce::AccessibilityHandler::postAnnouncement(spoken, juce::AccessibilityHandler::AnnouncementPriority::low);
}

// Lays the parts out top to bottom for the current width and answers the height they need.
int CardLayoutAddPanel::arrange() {
    const int width = getWidth() - 2 * kPad;
    // Each row's place in the list, under a module name wherever the module changes.
    rowTops_.clear();
    std::vector<std::pair<int, juce::String>> heads;
    int listH = 0;
    juce::String group;
    std::vector<CardLayoutAddRow*> pinned;
    for (auto* row : rows_) {
        const auto& control = row->getControl();
        if (control.alwaysListed) {
            pinned.push_back(row);
            rowTops_.push_back(kPinnedTop);
            continue;
        }
        if (grouped_ && control.group.isNotEmpty() && control.group != group) {
            group = control.group;
            heads.emplace_back(listH, group);
            listH += kHeaderH;
        }
        rowTops_.push_back(listH);
        listH += CardLayoutAddRow::kHeight;
    }
    const int rowsH = std::min(listH, kMaxVisibleRows * CardLayoutAddRow::kHeight);
    int y = kPad;
    search_->setBounds(kPad, y, width, kSearchH);
    y += kSearchH + kGap;
    count_.setBounds(kPad, y, width, kLineH);
    y += kLineH + kGap;
    viewport_.setBounds(kPad - 4, y, width + 8, rowsH);
    synth::ui::layoutAtVisibleWidth(viewport_, [this, listH](int w) { list_.setSize(w, listH); });
    while (headers_.size() < (int)heads.size()) {
        auto* header = headers_.add(new juce::Label());
        header->setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        header->setInterceptsMouseClicks(false, false);
        header->setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
        list_.addAndMakeVisible(header);
    }
    for (size_t i = 0; i < heads.size(); ++i) {
        headers_[(int)i]->setText(heads[i].second, juce::dontSendNotification);
        headers_[(int)i]->setBounds(4, heads[i].first, list_.getWidth() - 8, kHeaderH);
    }
    for (int i = 0; i < rows_.size(); ++i)
        if (rowTops_[(size_t)i] != kPinnedTop)
            rows_[i]->setBounds(0, rowTops_[(size_t)i], list_.getWidth(), CardLayoutAddRow::kHeight);
    y += rowsH + (rowsH > 0 ? kGap : 0);
    for (auto* row : pinned) {
        row->setBounds(kPad - 4, y, width + 8, CardLayoutAddRow::kHeight);
        y += CardLayoutAddRow::kHeight + kGap;
    }
    hint_.setBounds(kPad, y, width, kLineH);
    return y + kLineH + kPad;
}

void CardLayoutAddPanel::resized() { arrange(); }

bool CardLayoutAddPanel::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (onRequestClose)
        onRequestClose();
    return true;
}

bool CardLayoutAddPanel::focusIsInside() const {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && (focused == this || isParentOf(focused));
}

// A CallOutBox attaches its content after construction and only becomes the key window a moment after it
// is shown, so the search field takes focus as soon as the window can give it.
void CardLayoutAddPanel::timerCallback() {
    auto* peer = getPeer();
    if (peer != nullptr && isShowing() && !focusIsInside()) {
        if (!peer->isFocused()) {
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->toFront(true);
        } else {
            search_->grabKeyboardFocus();
        }
    }
    if (focusIsInside() || ++focusTries_ > kFocusTries)
        stopTimer();
}

void CardLayoutAddPanel::parentHierarchyChanged() {
    if (getParentComponent() != nullptr && !focusIsInside()) {
        focusTries_ = 0;
        startTimerHz(30);
    }
}

void CardLayoutAddPanel::visibilityChanged() {
    if (isShowing() && !focusIsInside() && !isTimerRunning()) {
        focusTries_ = 0;
        startTimerHz(30);
    }
}

CardLayoutAddPanel::~CardLayoutAddPanel() = default;

SearchPillField& CardLayoutAddPanel::getSearchFieldForTest() noexcept { return *search_; }

} // namespace synth::ui
