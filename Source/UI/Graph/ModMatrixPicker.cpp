#include "ModMatrixPicker.h"
#include "ModMatrixPickerRowAction.h"
#include "UI/Layout/SearchPillField.h"

#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Layout/SwitchGlide.h"
#include "UI/Layout/TagHue.h"
#include "UI/Layout/TextFit.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace synth::ui {

namespace {
constexpr int kWidth = 300;
constexpr int kMaxHeight = 360;
constexpr int kOuterPadding = 6;
constexpr int kSearchHeight = 26;
constexpr int kRowHeight = 24;
constexpr int kHeaderHeight = 20;
constexpr int kDetailRowHeight = 40; // a row with a second line
constexpr float kDetailFontSize = 11.0f;
constexpr float kRowFontSize = 13.0f;
constexpr float kHeaderFontSize = 11.0f;
constexpr int kSearchGap = 8;      // between the search field and the list
constexpr int kHighlightInset = 2; // the selection highlight's inset from the row's left edge
constexpr int kMarkGap = 8;        // highlight edge to the tick or plus, and the same again from it to the name
constexpr int kMarkSize = 8;       // a tick or plus is this wide
constexpr int kGlyphGutter = kMarkSize + kMarkGap; // mark and the gap after it, before the text of a gutter row
constexpr int kOverscan = 4 * kRowHeight; // rows kept past each edge of the view, so a scroll never shows a gap
constexpr int kActionSize = 20;           // a row's action button, square
constexpr float kHintFontSize = 11.0f;

struct Palette {
    juce::Colour panel = juce::Colours::darkgrey.darker(0.4f);
    juce::Colour border = juce::Colours::grey.darker();
    juce::Colour field = juce::Colours::black.withAlpha(0.35f);
    juce::Colour text = juce::Colours::white;
    juce::Colour muted = juce::Colours::grey;
    juce::Colour accent = juce::Colours::lightblue;
    juce::Colour success = juce::Colours::limegreen;
    synth::theme::Colors colors; // for the tag hues
    float radius = 6.0f;
};

// Theme tokens when the themed LookAndFeel is active, plain colours otherwise (headless tests, or a
// parentless CallOutBox window).
Palette paletteFor(juce::Component& comp) {
    Palette p;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&comp.getLookAndFeel())) {
        const auto& c = lf->getTheme().colors;
        p.panel = c.surface;
        p.border = c.border;
        p.field = c.bg0;
        p.text = c.textPrimary;
        p.muted = c.textMuted;
        p.accent = c.accent;
        p.success = c.success;
        p.colors = c;
        p.radius = lf->getTheme().metrics.cornerRadius;
    }
    return p;
}

} // namespace

// One header or item line in view: a recycled component bound to an entry of the list. It keeps the fade the filter
// steers, and reports a click and its own hover by entry so the picker keeps the highlight.
class ModMatrixPicker::Row
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    explicit Row(ModMatrixPicker& owner)
        : owner_(owner) {
        fade.onFrame = [this] { owner_.onRowFadeFrame(); };
        actionButton_.setComponentID("rowAction");
        addChildComponent(actionButton_);
        actionButton_.onPress = [this] {
            if (entry_ >= 0 && !header_)
                owner_.pressAction(entry_);
        };
    }

    RowActionButton* actionButton() noexcept { return actionButton_.isVisible() ? &actionButton_ : nullptr; }

    FadeVisibility fade{this};

    int entry() const noexcept { return entry_; }
    float switchAmount() const noexcept { return switchGlide_.amount(); }
    void unbind() noexcept { entry_ = -1; }
    void bindHeader(int entry, const juce::String& text) {
        entry_ = entry;
        header_ = true;
        text_ = text;
        detail_ = {};
        tag_ = {};
        isCurrent_ = ticked_ = isNew_ = gutter_ = backRow_ = false;
        hint_ = {};
        switchOn_.reset();
        actionButton_.setVisible(false);
        setTitle(text);
        spoken_ = {};
        setTooltip({});
        setEnabled(true);
        setInterceptsMouseClicks(false, false);
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
    // A disabled row is announced as unavailable and takes no pick; its detail says why.
    void bindItem(int entry, const Item& item, bool isCurrent, bool gutter) {
        // The switch glides only when this very entry stays bound; any other bind lands at once.
        const bool sameEntry = entry_ == entry && !header_ && itemId_ == item.id && switchOn_.has_value();
        itemId_ = item.id;
        entry_ = entry;
        header_ = false;
        text_ = item.text;
        detail_ = item.detail;
        isCurrent_ = isCurrent;
        backRow_ = item.backRow;
        ticked_ = item.ticked;
        isNew_ = item.isNew;
        tag_ = item.tag;
        hint_ = item.hint;
        switchOn_ = item.switchOn;
        if (switchOn_)
            switchGlide_.retarget(*switchOn_, sameEntry);
        gutter_ = gutter;
        actionButton_.setVisible(item.action.has_value());
        if (item.action)
            actionButton_.bind(*item.action);
        const auto spoken = detail_.isNotEmpty() ? text_ + ", " + detail_ : text_;
        const auto tagged = tag_.isNotEmpty() ? spoken + ", " + tag_ : spoken;
        const auto announced = switchOn_ ? tagged + (*switchOn_ ? ", on" : ", off") : tagged;
        setTitle(item.accessibleName.isNotEmpty() ? item.accessibleName : announced);
        spoken_ = spoken;
        fitTooltip();
        setEnabled(item.enabled);
        setInterceptsMouseClicks(true, true);
        setMouseCursor(item.enabled ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void setHighlighted(bool on) {
        if (highlighted_ != on) {
            highlighted_ = on;
            repaint();
        }
    }
    void setActionSelected(bool on) { actionButton_.setSelected(on); }
    void setPalette(const Palette& p) {
        palette_ = p;
        actionButton_.setColours(p.muted, p.accent);
        repaint();
    }
    void resized() override {
        auto content = getLocalBounds().reduced(12, 0);
        actionButton_.setBounds(content.removeFromRight(kActionSize).withSizeKeepingCentre(kActionSize, kActionSize));
        fitTooltip();
    }
    // The (trimmed) search query whose matched letters this row paints highlighted.
    void setQuery(const juce::String& query) {
        if (query_ != query) {
            query_ = query;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds();
        if (header_) {
            g.setColour(palette_.muted);
            g.setFont(juce::Font(juce::FontOptions(kHeaderFontSize, juce::Font::bold)));
            g.drawText(text_, bounds.reduced(6, 0), juce::Justification::centredLeft, true);
            return;
        }
        if (highlighted_) {
            g.setColour(palette_.accent.withAlpha(0.25f));
            g.fillRoundedRectangle(bounds.toFloat().reduced((float)kHighlightInset, 1.0f), 3.0f);
        }
        // The row a combo currently holds is set apart by colour and weight, not by a glyph.
        const auto textColour = !isEnabled() ? palette_.muted : isCurrent_ ? palette_.accent : palette_.text;
        const auto font = rowFont();
        const auto fill = palette_.accent.withAlpha(0.28f);
        auto content = contentArea();
        if (gutter_)
            paintMark(g, content.removeFromLeft(kGlyphGutter));
        if (actionButton_.isVisible())
            content.removeFromRight(kActionSize + 6);
        if (isNew_)
            paintTag(g, content, "New");
        else if (tag_.isNotEmpty())
            paintTag(g, content, tag_);
        if (switchOn_) // before its tag: the accent pill with the knob right when on, an outline when off
            switchGlide_.paint(g, SwitchGlide::takeFromRight(content).toFloat(),
                               {palette_.accent, palette_.muted, palette_.panel});
        if (hint_.isNotEmpty())
            paintHint(g, content);
        if (detail_.isEmpty()) {
            drawSearchHighlightedText(g, text_, query_, content, font, textColour, fill, palette_.accent);
            return;
        }
        auto lines = content.withTrimmedTop(3).withTrimmedBottom(3);
        drawSearchHighlightedText(g, text_, query_, lines.removeFromTop(lines.getHeight() / 2), font, textColour, fill,
                                  palette_.accent);
        drawSearchHighlightedText(g, detail_, query_, lines, juce::Font(juce::FontOptions(kDetailFontSize)),
                                  palette_.muted, fill, palette_.accent);
    }

    // Where the row's lines start and end: a gutter row starts its mark kMarkGap in from the highlight's left edge.
    juce::Rectangle<int> contentArea() const {
        auto content = getLocalBounds().reduced(12, 0);
        if (gutter_)
            content.setLeft(kHighlightInset + kMarkGap);
        return content;
    }

    // The tick of the current item, or the green plus of a row that creates, in the first kMarkSize of its gutter.
    void paintMark(juce::Graphics& g, juce::Rectangle<int> gutter) const {
        const auto centre = gutter.removeFromLeft(kMarkSize).toFloat().getCentre();
        if (backRow_) {
            juce::Path chevron;
            chevron.startNewSubPath(centre.x + 2.5f, centre.y - 4.5f);
            chevron.lineTo(centre.x - 2.5f, centre.y);
            chevron.lineTo(centre.x + 2.5f, centre.y + 4.5f);
            g.setColour(palette_.accent);
            g.strokePath(chevron,
                         juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        } else if (isNew_) {
            g.setColour(palette_.success);
            g.drawLine(centre.x - 4.0f, centre.y, centre.x + 4.0f, centre.y, 1.6f);
            g.drawLine(centre.x, centre.y - 4.0f, centre.x, centre.y + 4.0f, 1.6f);
        } else if (ticked_) {
            juce::Path tick;
            tick.startNewSubPath(centre.x - 4.0f, centre.y);
            tick.lineTo(centre.x - 1.5f, centre.y + 3.0f);
            tick.lineTo(centre.x + 4.0f, centre.y - 3.5f);
            g.setColour(isEnabled() ? palette_.accent : palette_.muted);
            g.strokePath(tick, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // The width left for the text lines once the gutter, action button, tag, switch and hint have taken theirs: the
    // same takes paint() makes, in the same order.
    juce::Rectangle<int> textArea() const {
        auto content = contentArea();
        if (gutter_)
            content.removeFromLeft(kGlyphGutter);
        if (actionButton_.isVisible())
            content.removeFromRight(kActionSize + 6);
        if (isNew_ || tag_.isNotEmpty())
            content.removeFromRight(tagWidth(isNew_ ? juce::String("New") : tag_) + 6);
        if (switchOn_)
            SwitchGlide::takeFromRight(content);
        if (hint_.isNotEmpty())
            content.removeFromRight(hintWidth(content) + 8);
        return content;
    }

    // The hover words ("Name, detail") show only while a line of the row is cut off: a tooltip that repeats what is
    // already on screen is noise. Runs on a bind and on every resize, since a scrollbar or a resize moves the cut.
    void fitTooltip() {
        const int width = textArea().getWidth();
        const bool cut =
            !header_ && spoken_.isNotEmpty() &&
            (textIsCut(rowFont(), text_, width) ||
             (detail_.isNotEmpty() && textIsCut(juce::Font(juce::FontOptions(kDetailFontSize)), detail_, width)));
        setTooltip(cut ? spoken_ : juce::String());
    }

    juce::Font rowFont() const {
        return juce::Font(
            juce::FontOptions(kRowFontSize, isCurrent_ || backRow_ ? juce::Font::bold : juce::Font::plain));
    }

    // A tag ("New", or the row's kind word) at the row's right edge, which takes that width off `content`.
    void paintTag(juce::Graphics& g, juce::Rectangle<int>& content, const juce::String& label) const {
        const auto box = content.removeFromRight(tagWidth(label)).withSizeKeepingCentre(tagWidth(label), kTagHeight);
        content.removeFromRight(6);
        drawTag(g, box.toFloat(), label, palette_.colors);
    }

    int hintWidth(const juce::Rectangle<int>& content) const {
        const juce::Font font{juce::FontOptions(kHintFontSize)};
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font, hint_, 0.0f, 0.0f);
        return juce::jmin((int)std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth()) + 2, content.getWidth() / 2);
    }

    // A muted note (an action's key) right-aligned before the tag; it never squeezes the row's own text below half.
    void paintHint(juce::Graphics& g, juce::Rectangle<int>& content) const {
        g.setColour(palette_.muted);
        g.setFont(juce::Font{juce::FontOptions(kHintFontSize)});
        g.drawText(hint_, content.removeFromRight(hintWidth(content)), juce::Justification::centredRight, true);
        content.removeFromRight(8);
    }

    void mouseEnter(const juce::MouseEvent&) override {
        if (entry_ >= 0 && !header_)
            owner_.hoverEntry(entry_);
    }
    void mouseMove(const juce::MouseEvent&) override {
        if (entry_ >= 0 && !header_ && !highlighted_)
            owner_.hoverEntry(entry_);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { // a right-click asks for the row's menu and never picks it
            if (entry_ >= 0 && !header_)
                owner_.requestRowMenu(entry_, std::nullopt);
            return;
        }
        if (entry_ >= 0 && !header_ && isEnabled() && getLocalBounds().contains(e.getPosition()))
            owner_.chooseEntry(entry_);
    }

private:
    ModMatrixPicker& owner_;
    int entry_ = -1;
    bool header_ = false;
    juce::String text_;
    juce::String detail_;
    juce::String tag_;
    juce::String hint_;
    juce::String spoken_; // the name and detail the tooltip says while a line is cut
    juce::String query_;
    std::optional<bool> switchOn_;
    int itemId_ = -1;
    SwitchGlide switchGlide_{*this};
    RowActionButton actionButton_;
    bool isCurrent_ = false;
    bool ticked_ = false;
    bool isNew_ = false;
    bool gutter_ = false;
    Palette palette_;
    bool backRow_ = false;
    bool highlighted_ = false;
};

ModMatrixPicker::ModMatrixPicker(juce::String what, std::vector<Item> items, int selectedId,
                                 std::function<void(int)> onChoose)
    : what_(std::move(what))
    , items_(std::move(items))
    , selectedId_(selectedId)
    , onChoose_(std::move(onChoose))
    , searchEditor_(std::make_unique<SearchPillField>()) {
    setComponentID("modMatrixPicker");
    setTitle("Modulation " + what_ + " picker");
    setWantsKeyboardFocus(false);

    searchEditor_->setComponentID("modMatrixPickerSearch");
    searchEditor_->setTitle("Search modulation " + what_ + "s");
    searchEditor_->setSearchTooltip("Type to filter. Up and Down move, Return picks, Escape closes.");
    searchEditor_->onTextChange = [this] { applyFilter(); };
    searchEditor_->onNavigationKey = [this](const juce::KeyPress& key) {
        if (key == juce::KeyPress::downKey) {
            moveHighlight(1);
            return true;
        }
        if (key == juce::KeyPress::upKey) {
            moveHighlight(-1);
            return true;
        }
        if (key == juce::KeyPress::returnKey) {
            if (actionSelected_ && !visibleItems_.empty())
                pressAction(visibleItems_[(size_t)highlighted_]);
            else
                chooseHighlighted();
            return true;
        }
        // Tab (or Right at the end of the text) steps onto the highlighted row's action button; Shift+Tab or Left
        // steps back. A row with no button lets Tab do what it always does.
        const bool atEnd = searchEditor_->getCaretPosition() >= searchEditor_->getTotalNumChars();
        if (key == juce::KeyPress(juce::KeyPress::tabKey) || (key == juce::KeyPress::rightKey && atEnd))
            return selectAction(true);
        if (key == juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0) ||
            (key == juce::KeyPress::leftKey && actionSelected_))
            return selectAction(false);
        if (handleRowKey(key))
            return true;
        if (key == juce::KeyPress::escapeKey) { // the command palette hosts this picker in a window of its own
            dismiss();
            return true;
        }
        return false;
    };
    addAndMakeVisible(*searchEditor_);

    addAndMakeVisible(viewport_);
    viewport_.setViewedComponent(&rowColumn_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setWantsKeyboardFocus(false); // the search field keeps focus; Up/Down scroll the highlight
    viewport_.onViewMoved = [this] { syncRows(); };

    listFade_.onFrame = [this] { applyListSlide(); };
    rebuildRows();
    applyColours();
    setSize(kWidth, preferredHeight());
}

ModMatrixPicker::~ModMatrixPicker() {
    if (onClosed)
        onClosed();
}

void ModMatrixPicker::rebuildRows() {
    buildEntries();
    applyFilter();
}

void ModMatrixPicker::buildEntries() {
    for (auto& entry : entries_)
        if (entry.row != nullptr)
            releaseRow(entry);
    entries_.clear();
    entries_.reserve(items_.size());
    laidOut_ = false;
    markGutter_ = std::any_of(items_.begin(), items_.end(), [](const Item& i) { return i.ticked || i.isNew; });

    juce::String currentCategory;
    bool first = true;
    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        if (item.category.isNotEmpty() && (first || item.category != currentCategory)) {
            Entry header;
            header.header = true;
            header.item = (int)i;
            header.height = kHeaderHeight;
            entries_.push_back(std::move(header));
        }
        first = false;
        currentCategory = item.category;
        Entry entry;
        entry.item = (int)i;
        entry.height = item.detail.isNotEmpty() ? kDetailRowHeight : kRowHeight;
        entry.haystack = item.createsOnMatch ? item.searchText
                                             : item.text + " " + item.detail + " " + item.searchText + " " + item.tag;
        entries_.push_back(std::move(entry));
    }
}

// Takes a free component (or makes one) for the entry. Its fade is left landed on hidden; the caller decides.
ModMatrixPicker::Row& ModMatrixPicker::acquireRow(int entryIndex) {
    if (freeRows_.empty()) {
        pool_.push_back(std::make_unique<Row>(*this));
        rowColumn_.addChildComponent(*pool_.back());
        freeRows_.push_back(pool_.back().get());
    }
    auto* row = freeRows_.back();
    freeRows_.pop_back();
    auto& entry = entries_[(size_t)entryIndex];
    entry.row = row;
    if (entry.header) {
        row->bindHeader(entryIndex, items_[(size_t)entry.item].category);
    } else {
        const auto& item = items_[(size_t)entry.item];
        row->bindItem(entryIndex, item, item.id == selectedId_, markGutter_);
    }
    row->setPalette(paletteFor(*this));
    row->setQuery(displayQuery());
    const bool highlighted =
        !entry.header && !visibleItems_.empty() &&
        visibleItems_[(size_t)juce::jlimit(0, (int)visibleItems_.size() - 1, highlighted_)] == entryIndex;
    row->setHighlighted(highlighted);
    row->setActionSelected(highlighted && actionSelected_);
    return *row;
}

void ModMatrixPicker::releaseRow(Entry& entry) {
    entry.row->fade.snapTo(false);
    entry.row->unbind();
    freeRows_.push_back(entry.row);
    entry.row = nullptr;
}

// A header shows only while some row under it matches; the height is deliberately not recomputed
// here (see preferredHeight), so the popup keeps its size while the list shrinks.
void ModMatrixPicker::applyFilter() {
    query_ = searchEditor_->getText().trim();
    if (rowSource_) {
        applySourceRows();
        return;
    }
    const auto words = searchQueryWords(query_);
    visibleItems_.clear();
    Entry* pendingHeader = nullptr;
    bool headerHasMatch = false;
    // Word by word, in any order, ignoring case: "osc 8" finds "Oscillator 8" (synth::ui::searchMatches).
    int bestIndex = -1;
    int bestScore = 0;
    for (size_t i = 0; i < entries_.size(); ++i) {
        auto& entry = entries_[i];
        entry.wasShown = entry.shown;
        if (entry.header) {
            if (pendingHeader != nullptr)
                pendingHeader->shown = headerHasMatch;
            pendingHeader = &entry;
            headerHasMatch = false;
            continue;
        }
        const auto& item = items_[(size_t)entry.item];
        const bool found = searchWordsMatch(entry.haystack, words) && !(item.createsOnMatch && query_.isEmpty());
        entry.shown = found || (item.isNew && !item.createsOnMatch); // a row that creates stays, however little the
                                                                     // query finds, unless it only creates on a match
        headerHasMatch = headerHasMatch || entry.shown;
        if (!entry.shown)
            continue;
        if (found && item.enabled) {
            const int score = searchWordsScore(entry.haystack, words);
            if (bestIndex < 0 || score < bestScore) {
                bestIndex = (int)visibleItems_.size();
                bestScore = score;
            }
        }
        visibleItems_.push_back((int)i);
    }
    if (pendingHeader != nullptr)
        pendingHeader->shown = headerHasMatch;

    steerRows();
    laidOut_ = true;
    // The best match leads on a query (the first among equals); with none pickable the highlight stays on the first
    // row. After the jump to the top, so a best match further down stays scrolled into view.
    setHighlight(query_.isNotEmpty() && bestIndex >= 0 ? bestIndex : nextPickable(-1, 1));
}

// The caller found and ordered the rows: every one shows, and the highlight starts on the first that can be picked.
void ModMatrixPicker::applySourceRows() {
    auto rows = rowSource_(query_);
    items_ = std::move(rows.items);
    sourceHighlight_ = rows.highlight;
    buildEntries();
    // A ranked list has no current row and its switches sit at the right; a level's back chevron and tick need the
    // gutter.
    markGutter_ = std::any_of(items_.begin(), items_.end(), [](const Item& i) { return i.ticked || i.backRow; });
    visibleItems_.clear();
    for (size_t i = 0; i < entries_.size(); ++i)
        if (!entries_[i].header)
            visibleItems_.push_back((int)i);
    actionSelected_ = false;
    steerRows();
    laidOut_ = true;
    int first = nextPickable(-1, 1);
    if (!visibleItems_.empty() && itemAtVisible(first).backRow)
        first = nextPickable(first, 1);
    setHighlight(first);
}

void ModMatrixPicker::reloadRows(const juce::String& query, int slideFromX) {
    searchEditor_->setText(query, juce::dontSendNotification);
    applyFilter();
    listSlideX_ = prefersReducedMotion() ? 0 : slideFromX;
    listFade_.snapTo(false);
    listFade_.setShown(true);
    applyListSlide();
}

// The list sits `listSlideX_` px off its place at the start of a fade-in and glides home with the fade.
void ModMatrixPicker::applyListSlide() {
    const float left = listFade_.isFading() ? 1.0f - listFade_.progress() : 0.0f;
    viewport_.setTransform(juce::AffineTransform::translation(left * (float)listSlideX_, 0.0f));
}

juce::String ModMatrixPicker::getSearchText() const { return searchEditor_->getText(); }

void ModMatrixPicker::setRowSource(std::function<QueryRows(const juce::String&)> rowsFor) {
    rowSource_ = std::move(rowsFor);
    applyFilter();
}

// A filter pass restarts the list at the top. Only what lands in that first screenful is animated: a row with a
// component follows the filter from its current opacity, a row newly shown there fades in, and everything further down
// just takes its new state. Nothing here costs more than the screenful, whatever the list's length.
void ModMatrixPicker::steerRows() {
    syncing_ = true;
    viewport_.setViewPosition(0, 0);
    const int bottom = viewport_.getViewHeight() + kOverscan;
    int targetY = 0;
    for (size_t i = 0; i < entries_.size(); ++i) {
        auto& entry = entries_[i];
        const bool inWindow = targetY < bottom;
        if (entry.row != nullptr) {
            ++rowsSteered_;
            entry.row->setQuery(displayQuery());
            if (inWindow && laidOut_)
                entry.row->fade.setShown(entry.shown);
            else
                entry.row->fade.snapTo(entry.shown);
        } else if (entry.shown && inWindow) {
            ++rowsSteered_;
            auto& row = acquireRow((int)i);
            if (laidOut_ && !entry.wasShown)
                row.fade.setShown(true);
            else
                row.fade.snapTo(true);
        }
        targetY += entry.shown ? entry.height : 0;
    }
    layoutEntries();
    syncing_ = false;
    syncRows();
}

// A row the filter is taking out keeps a slot squeezed to its fade's progress, so the rows below slide up while it goes
// and one that comes back opens its slot the same way. Plain arithmetic over the list: only bound rows are components.
void ModMatrixPicker::layoutEntries() {
    int y = 0;
    for (auto& entry : entries_) {
        const bool fading = entry.row != nullptr && entry.row->fade.isFading();
        const int slot = fading        ? juce::roundToInt((float)entry.height * entry.row->fade.progress())
                         : entry.shown ? entry.height
                                       : 0;
        entry.y = y;
        y += slot;
    }
    const bool wasSyncing = std::exchange(syncing_, true); // a shrinking column moves the view: one sync, by the caller
    // Size the column first: its height decides whether the vertical scrollbar shows, and that decides the width every
    // row (including the ones laid out before the scrollbar appeared) takes.
    rowColumn_.setSize(juce::jmax(0, viewport_.getMaximumVisibleWidth()), juce::jmax(y, 1));
    const int width = juce::jmax(0, viewport_.getMaximumVisibleWidth());
    rowColumn_.setSize(width, juce::jmax(y, 1));
    for (auto& entry : entries_) {
        if (entry.row == nullptr)
            continue;
        const bool fading = entry.row->fade.isFading();
        const int slot = fading        ? juce::roundToInt((float)entry.height * entry.row->fade.progress())
                         : entry.shown ? entry.height
                                       : 0;
        entry.row->setBounds(0, entry.y, width, slot);
    }
    syncing_ = wasSyncing;
}

// Gives the rows in the view (and a few past it) a component and takes it back from the rest. A row that is still
// fading keeps its component until the fade has landed: its driver must not be stopped from inside its own frame.
void ModMatrixPicker::syncRows() {
    if (syncing_)
        return;
    syncing_ = true;
    const auto view = viewport_.getViewArea();
    const int top = view.getY() - kOverscan;
    const int bottom = view.getBottom() + kOverscan;
    const int width = juce::jmax(0, viewport_.getMaximumVisibleWidth());
    for (size_t i = 0; i < entries_.size(); ++i) {
        auto& entry = entries_[i];
        const bool inWindow = entry.shown && entry.y + entry.height > top && entry.y < bottom;
        if (entry.row != nullptr) {
            if (!inWindow && !entry.row->fade.isFading())
                releaseRow(entry);
        } else if (inWindow) {
            auto& row = acquireRow((int)i);
            row.setBounds(0, entry.y, width, entry.height);
            row.fade.snapTo(true);
        }
    }
    syncing_ = false;
}

void ModMatrixPicker::onRowFadeFrame() {
    layoutEntries();
    syncRows();
    if (!anyRowFading())
        setHighlight(highlighted_); // the rows have settled: keep the highlighted one in view
}

bool ModMatrixPicker::anyRowFading() const {
    return std::any_of(pool_.begin(), pool_.end(), [](const auto& row) { return row->fade.isFading(); });
}

bool ModMatrixPicker::isFilterFadingForTest() const { return anyRowFading(); }

// The whole unfiltered list decides the height (capped), so typing never resizes the popup.
int ModMatrixPicker::preferredHeight() const {
    int rowsHeight = 0;
    for (const auto& entry : entries_)
        rowsHeight += entry.height;
    const int footer = footerHeight_ > 0 ? footerHeight_ + 4 : 0;
    const int content =
        kOuterPadding + kSearchHeight + kSearchGap + juce::jmax(rowsHeight, kRowHeight) + footer + kOuterPadding;
    return juce::jlimit(kSearchHeight + kRowHeight + 2 * kOuterPadding + kSearchGap + footer, kMaxHeight + footer,
                        content);
}

void ModMatrixPicker::resized() {
    auto bounds = getLocalBounds().reduced(kOuterPadding);
    searchEditor_->setBounds(bounds.removeFromTop(kSearchHeight));
    bounds.removeFromTop(kSearchGap);
    if (footer_ != nullptr) {
        footer_->setBounds(bounds.removeFromBottom(footerHeight_));
        bounds.removeFromBottom(4);
    }
    viewport_.setBounds(bounds);
    layoutEntries();
    syncRows();
}

void ModMatrixPicker::setItems(std::vector<Item> items) {
    finishRowEdit(false);
    items_ = std::move(items);
    rebuildRows();
    applyColours();
    setSize(kWidth, preferredHeight());
    listFade_.snapTo(false);
    listFade_.setShown(true);
}

void ModMatrixPicker::setFooter(std::unique_ptr<juce::Component> footer, int height) {
    footer_ = std::move(footer);
    footerHeight_ = footer_ != nullptr ? height : 0;
    if (footer_ != nullptr)
        addAndMakeVisible(*footer_);
    setSize(kWidth, preferredHeight());
    resized();
}

void ModMatrixPicker::clearFooter() { setFooter(nullptr, 0); }

void ModMatrixPicker::paint(juce::Graphics& g) {
    const auto p = paletteFor(*this);
    auto bounds = getLocalBounds().toFloat();
    g.setColour(p.panel);
    g.fillRoundedRectangle(bounds, p.radius);
    g.setColour(p.border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), p.radius, 1.0f);
}

// The picker is a focus target as a whole (its search field holds focus), so it gets the same
// accent outline every other keyboard-reachable panel does.
void ModMatrixPicker::paintOverChildren(juce::Graphics& g) { paintFocusRegionOutline(*this, g); }

void ModMatrixPicker::applyColours() {
    const auto p = paletteFor(*this);
    searchEditor_->setPlaceholder(placeholder_.isNotEmpty() ? placeholder_ : "Search " + what_ + "s");
    for (const auto& row : pool_)
        row->setPalette(p);
    repaint();
}

void ModMatrixPicker::lookAndFeelChanged() { applyColours(); }

// A CallOutBox attaches its content after construction, so the LookAndFeel and the focus target
// only become real once this component has a parent.
void ModMatrixPicker::parentHierarchyChanged() {
    applyColours();
    if (isShowing())
        searchEditor_->grabKeyboardFocus();
}

const ModMatrixPicker::Item& ModMatrixPicker::itemAtVisible(int visibleIndex) const {
    return items_[(size_t)entries_[(size_t)visibleItems_[(size_t)visibleIndex]].item];
}

void ModMatrixPicker::setHighlight(int visibleItemIndex) {
    if (visibleItems_.empty()) {
        highlighted_ = 0;
        return;
    }
    const int next = juce::jlimit(0, (int)visibleItems_.size() - 1, visibleItemIndex);
    if (next != highlighted_)
        actionSelected_ = false; // the action selection belongs to the row it was made on
    highlighted_ = next;
    const int target = visibleItems_[(size_t)highlighted_];
    for (const auto& row : pool_) {
        row->setHighlighted(row->entry() == target);
        row->setActionSelected(row->entry() == target && actionSelected_);
    }

    // Keep the highlighted row inside the viewport; the move gives it a component if it had none.
    const auto& entry = entries_[(size_t)target];
    const auto view = viewport_.getViewArea();
    if (view.isEmpty())
        return; // not laid out yet (the constructor): a zero-height view would scroll the first rows out of sight
    if (entry.y < view.getY())
        viewport_.setViewPosition(0, entry.y);
    else if (entry.y + entry.height > view.getBottom())
        viewport_.setViewPosition(0, entry.y + entry.height - view.getHeight());
}

// The next pickable visible item after `from` in direction `step`, wrapping: Up from the first row lands on the last
// and Down from the last on the first, like a macOS menu, VS Code quick-open, Raycast and Spotlight (a search list,
// unlike a focus walk, wraps). Disabled rows are skipped, also across the wrap. `from` itself when no other row is
// pickable (one item, or all disabled): the highlight stays and a pick on a disabled row does nothing.
int ModMatrixPicker::nextPickable(int from, int step) const {
    const int count = (int)visibleItems_.size();
    for (int k = 1; k < count; ++k) {
        const int i = (((from + step * k) % count) + count) % count;
        if (itemAtVisible(i).enabled)
            return i;
    }
    return juce::jmax(from, 0);
}

// Keyboard focus stays in the search field and most rows have no component to read, so the move is spoken.
void ModMatrixPicker::moveHighlight(int delta) {
    const int before = highlighted_;
    setHighlight(nextPickable(highlighted_, delta < 0 ? -1 : 1));
    if (highlighted_ != before && !visibleItems_.empty())
        juce::AccessibilityHandler::postAnnouncement(itemAtVisible(highlighted_).text,
                                                     juce::AccessibilityHandler::AnnouncementPriority::low);
}

void ModMatrixPicker::hoverEntry(int entryIndex) {
    if (!items_[(size_t)entries_[(size_t)entryIndex].item].enabled)
        return;
    const auto it = std::lower_bound(visibleItems_.begin(), visibleItems_.end(), entryIndex);
    if (it != visibleItems_.end() && *it == entryIndex)
        setHighlight((int)(it - visibleItems_.begin()));
}

void ModMatrixPicker::chooseHighlighted() {
    if (!visibleItems_.empty())
        chooseEntry(visibleItems_[(size_t)juce::jlimit(0, (int)visibleItems_.size() - 1, highlighted_)]);
}

// Reports the pick, then closes. The callback is copied first: closing is asynchronous, but nothing
// here may depend on that.
void ModMatrixPicker::chooseEntry(int entryIndex) {
    auto& item = items_[(size_t)entries_[(size_t)entryIndex].item];
    if (!item.enabled)
        return;
    const int id = item.id;
    auto callback = onChoose_;
    if (item.keepsOpen) {
        if (callback)
            callback(id);
        return;
    }
    if (item.switchOn) {
        // An on/off row flips where it is and the list stays open; the callback applies the new state.
        item.switchOn = !*item.switchOn;
        if (auto* row = entries_[(size_t)entryIndex].row)
            row->bindItem(entryIndex, item, item.id == selectedId_, markGutter_);
        juce::AccessibilityHandler::postAnnouncement(item.text + (*item.switchOn ? ", on" : ", off"),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
        if (callback)
            callback(id);
        return;
    }
    dismiss();
    if (callback)
        callback(id);
}

// The row's action button, by click or by Tab then Return: closes like a pick, then reports the row.
void ModMatrixPicker::pressAction(int entryIndex) {
    const auto& item = items_[(size_t)entries_[(size_t)entryIndex].item];
    if (!item.enabled || !item.action)
        return;
    const int id = item.id;
    auto callback = onRowAction;
    dismiss();
    if (callback)
        callback(id);
}

// Puts the highlight on (or takes it off) the highlighted row's action button. False when there is nothing to do, so
// the key keeps its usual meaning.
bool ModMatrixPicker::selectAction(bool on) {
    if (visibleItems_.empty() || on == actionSelected_)
        return false;
    const int target = visibleItems_[(size_t)highlighted_];
    const auto& item = items_[(size_t)entries_[(size_t)target].item];
    if (on && (!item.action || !item.enabled))
        return false;
    actionSelected_ = on;
    if (auto* row = entries_[(size_t)target].row)
        row->setActionSelected(on);
    juce::AccessibilityHandler::postAnnouncement(on ? item.action->title : item.text,
                                                 juce::AccessibilityHandler::AnnouncementPriority::low);
    return true;
}

void ModMatrixPicker::setAccessibleNames(const juce::String& pickerTitle, const juce::String& searchTitle) {
    setTitle(pickerTitle);
    searchEditor_->setTitle(searchTitle);
}

void ModMatrixPicker::setSearchPlaceholder(const juce::String& text) {
    placeholder_ = text;
    applyColours();
}

void ModMatrixPicker::dismiss() {
    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
        synth::ui::PopupMotion::dismissCallOut(*box);
    else if (onDismissRequested)
        onDismissRequested();
}

// ---- Test seams ----

void ModMatrixPicker::setSearchTextForTest(const juce::String& text) {
    searchEditor_->setText(text, juce::dontSendNotification);
    applyFilter();
}

juce::String ModMatrixPicker::getSearchTextForTest() const { return searchEditor_->getText(); }

std::vector<juce::String> ModMatrixPicker::getVisibleRowNamesForTest() const {
    std::vector<juce::String> names;
    for (const auto& entry : entries_)
        if (entry.shown)
            names.push_back(entry.header ? items_[(size_t)entry.item].category : items_[(size_t)entry.item].text);
    return names;
}

std::vector<juce::String> ModMatrixPicker::getVisibleItemTextsForTest() const {
    std::vector<juce::String> names;
    for (int i = 0; i < (int)visibleItems_.size(); ++i)
        names.push_back(itemAtVisible(i).text);
    return names;
}

std::vector<juce::String> ModMatrixPicker::getVisibleItemDetailsForTest() const {
    std::vector<juce::String> details;
    for (int i = 0; i < (int)visibleItems_.size(); ++i)
        details.push_back(itemAtVisible(i).detail);
    return details;
}

std::vector<std::vector<SearchSpan>> ModMatrixPicker::getVisibleItemHighlightSpansForTest() const {
    std::vector<std::vector<SearchSpan>> spans;
    for (int i = 0; i < (int)visibleItems_.size(); ++i)
        spans.push_back(searchHighlightSpans(itemAtVisible(i).text, displayQuery()));
    return spans;
}

bool ModMatrixPicker::isVisibleItemTickedForTest(int index) const {
    return index >= 0 && index < (int)visibleItems_.size() && itemAtVisible(index).ticked;
}

bool ModMatrixPicker::isVisibleItemNewForTest(int index) const {
    return index >= 0 && index < (int)visibleItems_.size() && itemAtVisible(index).isNew;
}

bool ModMatrixPicker::isHighlightInViewForTest() const {
    if (visibleItems_.empty())
        return false;
    const auto& entry = entries_[(size_t)visibleItems_[(size_t)highlighted_]];
    return entry.row != nullptr && viewport_.getViewArea().contains(entry.row->getBounds());
}

bool ModMatrixPicker::isFirstEntryInViewForTest() const {
    if (entries_.empty())
        return false;
    const auto* row = entries_.front().row;
    return row != nullptr && viewport_.getViewArea().contains(row->getBounds());
}

juce::String ModMatrixPicker::getSearchPlaceholderForTest() const { return searchEditor_->getTextToShowWhenEmpty(); }

bool ModMatrixPicker::isVisibleItemPickableForTest(int index) const {
    return index >= 0 && index < (int)visibleItems_.size() && itemAtVisible(index).enabled;
}

void ModMatrixPicker::chooseVisibleItemForTest(int index) {
    if (index >= 0 && index < (int)visibleItems_.size())
        chooseEntry(visibleItems_[(size_t)index]);
}

std::optional<float> ModMatrixPicker::getVisibleItemSwitchAmountForTest(int index) const {
    if (index < 0 || index >= (int)visibleItems_.size() || !itemAtVisible(index).switchOn)
        return std::nullopt;
    const auto* row = entries_[(size_t)visibleItems_[(size_t)index]].row;
    return row != nullptr ? std::optional<float>(row->switchAmount()) : std::nullopt;
}

std::optional<bool> ModMatrixPicker::getVisibleItemSwitchForTest(int index) const {
    if (index < 0 || index >= (int)visibleItems_.size())
        return std::nullopt;
    return itemAtVisible(index).switchOn;
}

juce::Component* ModMatrixPicker::getVisibleItemActionButtonForTest(int index) const {
    if (index < 0 || index >= (int)visibleItems_.size())
        return nullptr;
    auto* row = entries_[(size_t)visibleItems_[(size_t)index]].row;
    return row != nullptr ? row->actionButton() : nullptr;
}

bool ModMatrixPicker::sendKeyForTest(const juce::KeyPress& key) { return searchEditor_->keyPressed(key); }

juce::TextEditor& ModMatrixPicker::getSearchEditorForTest() noexcept { return *searchEditor_; }

void ModMatrixPicker::setSearchShortcutHint(const juce::String& key) { searchEditor_->setShortcutHint(key); }

} // namespace synth::ui
