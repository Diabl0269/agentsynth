// AllEqsTrackList.cpp -- what the list shows: its rows, their Compare cells and the parts around them.
#include "AllEqsTrackList.h"
#include "AllEqsTrackListParts.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/ModuleViews/EQScan/EqScanResultLine.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr const char* kPlaysInto = "This EQ plays into this channel, so its sound is already in it";
constexpr const char* kTakesNoEq = "Its modules branch or are shared with another channel. Add the EQ on the canvas";
constexpr const char* kNobodyPlays = "No other track plays at the same time";
} // namespace

AllEqsTrackList::AllEqsTrackList(EqTrackListHost& host)
    : host_(host)
    , filter_(std::make_unique<SearchPillField>())
    , rows_(std::make_unique<Rows>(*this))
    , playing_(std::make_unique<EqTrackListRow>())
    , content_(std::make_unique<KeyedRows>())
    , scanResult_(std::make_unique<EqScanResultLine>()) {
    setComponentID("allEqsTrackList");
    filter_->setComponentID("allEqsFilter");
    filter_->setTitle("Filter tracks");
    filter_->setPlaceholder("Filter tracks");
    filter_->setSearchTooltip("Show only the tracks whose name holds this text");
    filter_->onTextChange = [this] { rebuild(FadeVisibility::canAnimateIn(this)); };
    filter_->onReturnKey = [this] { focusRows(); };
    filter_->onNavigationKey = [this](const juce::KeyPress& key) {
        if (!key.isKeyCode(juce::KeyPress::downKey) || key.getModifiers().isAnyModifierKeyDown())
            return false;
        focusRows();
        return true;
    };
    filter_->onEscapeKey = [this] {
        if (filter_->isEmpty())
            forwardEscapeToParents(*filter_);
        else
            filter_->clearText();
    };
    addAndMakeVisible(*filter_);

    addAndMakeVisible(*rows_);
    wire(*playing_, kPlayingKey);
    rows_->addAndMakeVisible(*playing_);
    content_->setWantsKeyboardFocus(false);
    content_->onLeaving = [](juce::Component& row) { static_cast<EqTrackListRow&>(row).letGo(); };
    viewport_.setViewedComponent(content_.get(), false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setWantsKeyboardFocus(false);
    rows_->addAndMakeVisible(viewport_);
    rows_->onResized = [this] { layOutRows(); };
    scanResult_->onHeightChanged = [this] { resized(); };
    addChildComponent(*scanResult_);
    rebuild(false);
}

AllEqsTrackList::~AllEqsTrackList() { followCompare(nullptr); }

void AllEqsTrackList::followCompare(EQCompareModel* model) {
    if (model == compare_)
        return;
    if (compare_ != nullptr)
        compare_->removeListener(this);
    compare_ = model;
    if (compare_ != nullptr)
        compare_->addListener(this);
}

void AllEqsTrackList::refresh() {
    directory_ = host_.directory();
    edited_ = host_.editedEq();
    rebuild(FadeVisibility::canAnimateIn(this));
}

void AllEqsTrackList::showScan(const EqScanListLook& scan) {
    if (scan == scan_)
        return;
    scan_ = scan;
    const bool animate = FadeVisibility::canAnimateIn(this);
    rebuild(animate);
    scanResult_->show(scan_.result, scan_.note, animate);
}

std::vector<synth::CompareRow> AllEqsTrackList::comparableTracks() const {
    return compare_ != nullptr ? compare_->channels().tracks : std::vector<synth::CompareRow>();
}

void AllEqsTrackList::letGo() {
    for (const auto& key : content_->order())
        if (auto* row = findRow(key))
            row->letGo();
}

void AllEqsTrackList::compareChanged() { rebuild(FadeVisibility::canAnimateIn(this)); }

EqTrackListRow* AllEqsTrackList::findRow(const juce::String& key) const {
    return key == kPlayingKey ? playing_.get() : content_->row<EqTrackListRow>(key);
}

juce::Component& AllEqsTrackList::getRowsArea() noexcept { return *rows_; }

std::vector<juce::String> AllEqsTrackList::listedKeys() const { return content_->order(); }

void AllEqsTrackList::rebuild(bool animate) {
    const bool countHadFocus = countHasFocus();
    const bool wasEmpty = content_->order().empty();
    const auto query = filter_->getText().trim();
    const auto shown = directory_.matching(query);
    playing_->setLook(playingLook(), nullptr, animate);

    content_->begin();
    int y = 0;
    for (const auto& row : shown) {
        const auto key = row.key;
        auto& line = static_cast<EqTrackListRow&>(content_->put(key, y, kRowHeight, animate, [this, &key] {
            auto made = std::make_unique<EqTrackListRow>();
            wire(*made, key);
            return made;
        }));
        auto look = lookOf(row);
        look.query = query;
        line.setLook(look, row.eq().isEmpty() ? nullptr : host_.eqNode(row.eq()), animate);
        y += kRowHeight;
    }
    content_->dropTheRest();
    content_->setSize(viewport_.getWidth(), y);
    if (wasEmpty != content_->order().empty())
        repaint();
    showCursor();
    if (countHadFocus && !countHasFocus()) // its count, or its whole row, is gone
        rows_->grabKeyboardFocus();
}

EqTrackListRow::Look AllEqsTrackList::playingLook() const {
    EqTrackListRow::Look look;
    look.sentence = true;
    look.row.kind = EqDirectoryRow::Kind::Folder;
    look.row.key = kPlayingKey;
    look.row.name = look.row.channel = "Playing at the same time";
    if (compare_ == nullptr)
        return look;
    const auto& strips = compare_->channels().playingTogether;
    look.cell = EqTrackListRow::Cell::Box;
    look.tick = compare_->tickOf(strips);
    if (strips.empty())
        look.cannotCompare = kNobodyPlays;
    return look;
}

// A row the model does not know is the edited channel itself, or one the EQ plays into.
EqTrackListRow::Look AllEqsTrackList::lookOf(const EqDirectoryRow& row) const {
    EqTrackListRow::Look look;
    look.row = row;
    look.edited = edited_.isNotEmpty() && row.eq() == edited_;
    if (row.strip.isNotEmpty() && row.eqs.empty())
        look.cannotAdd = row.takesEq ? "" : kTakesNoEq;
    if (look.edited)
        look.cell = EqTrackListRow::Cell::Editing;
    else if (const auto strips = stripsOf(row.compareId())) {
        look.cell = EqTrackListRow::Cell::Box;
        look.tick = compare_->tickOf(*strips);
    } else if (compare_ != nullptr && row.strip.isNotEmpty() && row.compareId().isNotEmpty()) {
        const auto& into = compare_->channels().playsInto;
        if (std::find(into.begin(), into.end(), row.strip) != into.end()) {
            look.cell = EqTrackListRow::Cell::Box;
            look.cannotCompare = kPlaysInto;
        }
    }
    if (const auto found = scan_.counts.find(row.compareId()); found != scan_.counts.end() && !look.edited)
        look.clashes = {row.channel, scan_.edited, found->second, scan_.stale};
    return look;
}

std::optional<std::vector<juce::String>> AllEqsTrackList::stripsOf(const juce::String& compareId) const {
    if (compare_ == nullptr || compareId.isEmpty())
        return std::nullopt;
    if (compareId == kPlayingKey)
        return compare_->channels().playingTogether;
    for (const auto* rows : {&compare_->channels().groups, &compare_->channels().tracks})
        for (const auto& row : *rows)
            if (row.id == compareId)
                return row.strips;
    return std::nullopt;
}

// By key, not by what the row shows now: a press reads the row again when it happens.
void AllEqsTrackList::wire(EqTrackListRow& row, const juce::String& key) {
    row.onPress = [this, key] {
        moveCursorTo(key, false);
        rows_->grabKeyboardFocus();
    };
    const auto eqOf = [this, key] {
        const auto* line = findRow(key);
        return line != nullptr ? line->getLook().row.eq() : juce::String();
    };
    row.onEdit = [this, eqOf] { host_.editEq(eqOf()); };
    row.onPower = [this, eqOf] { later([eq = eqOf()](EqTrackListHost& host) { host.toggleEq(eq); }); };
    row.onAdd = [this, key] { later([key](EqTrackListHost& host) { host.addEq(key); }); };
    row.onTick = [this, key] { toggleTick(key); };
    row.onPlaces = [this, key] {
        if (onShowPlaces)
            onShowPlaces(key);
    };
    row.getCount().onListKey = [this](const juce::KeyPress& pressed) { return countKeyPressed(pressed); };
}

// An edit rebuilds the graph and with it these rows, one of which is still handling its press.
void AllEqsTrackList::later(std::function<void(EqTrackListHost&)> action) {
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<AllEqsTrackList>(this), run = std::move(action)] {
            if (safe != nullptr)
                run(safe->host_);
        });
}

void AllEqsTrackList::toggleTick(const juce::String& key) {
    if (compare_ == nullptr)
        return;
    if (key == kPlayingKey)
        compare_->togglePlayingTogether();
    else if (const auto strips = stripsOf(key))
        compare_->toggle(*strips);
}

void AllEqsTrackList::resized() {
    auto area = getLocalBounds();
    filter_->setBounds(area.removeFromTop(kFilterHeight).reduced(EqTrackListColumns::kPadLeft, 8));
    area.removeFromTop(kHeaderHeight);
    scanResult_->setBounds(area.removeFromBottom(scanResult_->getEasedHeight()));
    rows_->setBounds(area);
}

void AllEqsTrackList::layOutRows() {
    auto area = rows_->getLocalBounds();
    playing_->setBounds(area.removeFromTop(kPlayingHeight));
    area.removeFromTop(1); // the line under it
    viewport_.setBounds(area);
    // The bar lies over the free end of the Compare column, so the boxes stay in line with the "Playing" one.
    content_->setSize(viewport_.getWidth(), content_->getHeight());
}

void AllEqsTrackList::paint(juce::Graphics& g) {
    using Columns = EqTrackListColumns;
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.fillAll(colors.surface);
    auto area = getLocalBounds();
    const auto filterRow = area.removeFromTop(kFilterHeight);
    g.setColour(colors.bg0);
    g.fillRect(area.withTrimmedLeft(Columns::kEdit));
    g.setColour(colors.border);
    g.fillRect(filterRow.withTop(filterRow.getBottom() - 1));

    const auto header = area.removeFromTop(kHeaderHeight);
    g.setFont(synth::theme::AppLookAndFeel::uiFont(13.0f).boldened());
    g.setColour(colors.accent);
    g.drawText("Edit", header.withWidth(Columns::kEdit).withTrimmedLeft(Columns::kPadLeft),
               juce::Justification::centredLeft, false);
    g.setColour(colors.textPrimary);
    g.drawText("Compare", header.withTrimmedLeft(Columns::kEdit), juce::Justification::centred, false);

    const auto playing = area.removeFromTop(kPlayingHeight + 1);
    g.setColour(colors.border);
    g.fillRect(playing.withTop(playing.getBottom() - 1));
    if (content_->order().empty() && !filter_->isEmpty()) {
        g.setColour(colors.textMuted);
        g.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f));
        g.drawText("No track with that name.",
                   area.withWidth(Columns::kEdit).withTrimmedLeft(Columns::kPadLeft).withHeight(36),
                   juce::Justification::centredLeft, true);
    }
}

} // namespace synth::ui
