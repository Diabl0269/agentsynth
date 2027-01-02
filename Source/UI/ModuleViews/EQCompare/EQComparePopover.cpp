// EQComparePopover.cpp -- the list's rows live by key (a strip's uuid, a folder's id), so a change to the project
// updates them in place: the focused row stays focused, and only what came or went fades.

#include "EQComparePopover.h"

#include "EQCompareRow.h"
#include "EQCompareText.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"
#include "UI/Theme/Theme.h"
#include <algorithm>
#include <map>

namespace synth::ui {

namespace {
constexpr int kListPad = 6;
constexpr int kTitleRow = 24;
constexpr int kHeadingRow = 22;
constexpr int kNoteHeight = 44;
constexpr int kEmptyHeight = 66;
constexpr const char* kPlayingKey = "playing";
constexpr const char* kPluginNote = "Tracks inside this project only. The plugin cannot hear the other tracks in your "
                                    "DAW.";
constexpr const char* kEmptyTitle = "No other tracks yet";
constexpr const char* kEmptyText = "This project has one track. Add another and it shows up here.";

void drawWrapped(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, float pt,
                 juce::Colour colour) {
    juce::AttributedString words;
    words.setWordWrap(juce::AttributedString::byWord);
    words.append(text, synth::theme::AppLookAndFeel::uiFont(pt), colour);
    words.draw(g, area.toFloat());
}

class ListHeading : public juce::Component {
public:
    explicit ListHeading(const juce::String& text) {
        setTitle(text);
        setInterceptsMouseClicks(false, false);
    }
    void paint(juce::Graphics& g) override {
        g.setColour(synth::theme::themeOf(*this).colors.textMuted);
        g.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f).boldened());
        g.drawText(getTitle(), getLocalBounds().withTrimmedLeft(kListPad).withTrimmedBottom(2),
                   juce::Justification::bottomLeft, false);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }
};
} // namespace

// Every row and heading, each fading and gliding on its own.
class EQComparePopover::List : public juce::Component {
public:
    struct Item {
        Item(List& list, std::unique_ptr<juce::Component> made)
            : component(std::move(made))
            , fade({component.get()})
            , glide(list) {}
        std::unique_ptr<juce::Component> component;
        FadeVisibility fade;
        KeyedPointTween glide;
        int y = 0;
    };

    std::map<juce::String, std::unique_ptr<Item>> items;
    std::vector<std::unique_ptr<Item>> leaving;
    std::vector<juce::String> order; // top to bottom

    EQCompareRow* row(const juce::String& key) const {
        const auto at = items.find(key);
        return at == items.end() ? nullptr : dynamic_cast<EQCompareRow*>(at->second->component.get());
    }

    /** Puts the item at `y`, made by `make` when it is new. */
    template <typename Make>
    juce::Component& put(const juce::String& key, int y, int height, bool animate, Make&& make) {
        auto& slot = items[key];
        const bool isNew = slot == nullptr;
        if (isNew) {
            slot = std::make_unique<Item>(*this, make());
            slot->fade.setFadeOutMs(FadeVisibility::kFadeInMs);
            slot->glide.onDirty = [this, item = slot.get()](juce::Rectangle<int>) { settle(*item); };
            addChildComponent(*slot->component);
        }
        auto& item = *slot;
        item.component->setSize(getWidth(), height);
        if (!isNew && animate && item.y != y)
            item.glide.retarget(0, item.glide.drawnAt(0, {0.0f, (float)item.y}), {0.0f, (float)y});
        item.y = y;
        settle(item);
        if (animate)
            item.fade.setShown(true);
        else
            item.fade.snapTo(true);
        order.push_back(key);
        return *item.component;
    }

    void resized() override {
        for (const auto& [key, item] : items)
            item->component->setSize(getWidth(), item->component->getHeight());
    }

    void settle(Item& item) {
        item.component->setTopLeftPosition(0, juce::roundToInt(item.glide.drawnAt(0, {0.0f, (float)item.y}).y));
    }

    /** Fades out what `order` no longer names; a focused row hands its focus to the nearest one left. */
    void dropTheRest() {
        std::erase_if(leaving, [](const auto& item) { return !item->fade.isFading(); });
        for (auto it = items.begin(); it != items.end();) {
            if (std::find(order.begin(), order.end(), it->first) != order.end()) {
                ++it;
                continue;
            }
            auto item = std::move(it->second);
            it = items.erase(it);
            const bool hadFocus = item->component->hasKeyboardFocus(false);
            if (hadFocus)
                focusNear(item->y);
            item->component->setWantsKeyboardFocus(false);
            item->fade.setShown(false);
            leaving.push_back(std::move(item));
        }
    }

    void focusNear(int y) {
        EQCompareRow* nearest = nullptr;
        for (const auto& key : order)
            if (auto* candidate = row(key))
                if (nearest == nullptr || std::abs(candidate->getY() - y) < std::abs(nearest->getY() - y))
                    nearest = candidate;
        if (nearest != nullptr)
            nearest->grabKeyboardFocus();
    }
};

EQComparePopover::EQComparePopover(std::shared_ptr<EQCompareModel> model)
    : model_(std::move(model))
    , list_(std::make_unique<List>()) {
    setComponentID("eqCompareList");
    setTitle("Compare with");
    viewport_.setViewedComponent(list_.get(), false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport_);
    arrows_.watchViewport(viewport_);
    viewport_.addKeyListener(this);
    model_->refresh(); // a strip's mute, say, tells nobody
    model_->addListener(this);
    rebuild(false);
    setSize(kWidth, wantedHeight());
}

EQComparePopover::~EQComparePopover() {
    heightEase_.stop(vblank_);
    viewport_.removeKeyListener(this);
    model_->removeListener(this);
}

std::vector<EQCompareRow*> EQComparePopover::getRows() const {
    std::vector<EQCompareRow*> rows;
    for (const auto& key : list_->order)
        if (auto* row = list_->row(key))
            rows.push_back(row);
    return rows;
}

void EQComparePopover::focusFirstRow() {
    if (const auto rows = getRows(); !rows.empty())
        rows.front()->grabKeyboardFocus();
    else
        grabKeyboardFocus();
}

int EQComparePopover::footHeight() const { return model_->isPlugin() ? kNoteHeight : 0; }

int EQComparePopover::wantedHeight() const {
    const int rows =
        model_->channels().tracks.empty() ? kEmptyHeight : std::min(list_->getHeight(), mostRows_ * kRowHeight);
    return 2 * kListPad + kTitleRow + rows + footHeight();
}

void EQComparePopover::fitRoomAbove(int height) {
    const int rows = (height - 2 * kListPad - kTitleRow - footHeight()) / kRowHeight;
    if (rows < kFewestRowsShown)
        return;
    mostRows_ = std::min(rows, kMostRowsShown);
    rebuild(false); // the scroll bar takes its width from the rows
    setSize(kWidth, wantedHeight());
}

void EQComparePopover::compareChanged() {
    rebuild(FadeVisibility::canAnimateIn(this));
    easeHeightTo(wantedHeight());
}

void EQComparePopover::easeHeightTo(int height) {
    heightEase_.stop(vblank_);
    if (height == getHeight())
        return;
    const double ms = motionMs(FadeVisibility::kFadeInMs, 0.0);
    if (ms <= 0.0 || !isShowing()) {
        setSize(kWidth, height);
        return;
    }
    const auto from = (float)getHeight();
    heightEase_.start(
        vblank_, ms, easeOutCubic,
        [this, from, height](float t) { setSize(kWidth, juce::roundToInt(lerp(from, (float)height, t))); },
        [this, height] { setSize(kWidth, height); });
}

void EQComparePopover::rebuild(bool animate) {
    const auto& channels = model_->channels();
    auto& list = *list_;
    list.order.clear();
    list.setSize(kWidth - 2 * kListPad, list.getHeight());
    int y = 0;

    const auto addRow = [&](const juce::String& key, const EQCompareRow::Look& look,
                            const std::vector<juce::String>& strips, std::function<void()> press) {
        auto& row = static_cast<EQCompareRow&>(
            list.put(key, y, kRowHeight, animate, [] { return std::make_unique<EQCompareRow>(); }));
        row.setComponentID("eqCompareRow:" + look.name);
        row.setLook(look);
        row.setTick(model_->tickOf(strips), animate);
        row.onClick = std::move(press);
        row.onUntickRest = [this, strips] { model_->untick(strips); };
        y += kRowHeight;
    };
    const auto addHeading = [&](const juce::String& text) {
        list.put("heading:" + text, y, kHeadingRow, animate, [&text] { return std::make_unique<ListHeading>(text); });
        y += kHeadingRow;
    };
    // By key, not by row: the press may rebuild the list, and the strips are the ones the row has by then.
    const auto press = [this](const juce::String& id) {
        return [this, id] {
            for (const auto* rows : {&model_->channels().groups, &model_->channels().tracks})
                for (const auto& row : *rows)
                    if (row.id == id) {
                        const auto strips = row.strips;
                        model_->toggle(strips);
                        return;
                    }
        };
    };

    if (!channels.playingTogether.empty())
        addRow(kPlayingKey,
               {"Playing at the same time",
                trackCountText((int)channels.playingTogether.size()),
                {},
                "Tick every track that plays while this one does: between the locators when they are set, else during "
                "its clips"},
               channels.playingTogether, [this] { model_->togglePlayingTogether(); });
    if (!channels.groups.empty()) {
        addHeading("Folders and buses");
        for (const auto& row : channels.groups)
            addRow(row.id,
                   {row.name, trackCountText((int)row.strips.size()), row.colour,
                    "Draw every track in " + row.name + " behind the curve"},
                   row.strips, press(row.id));
    }
    if (!channels.tracks.empty()) {
        if (!channels.groups.empty() || !channels.playingTogether.empty())
            addHeading("Tracks");
        for (const auto& row : channels.tracks)
            addRow(row.id,
                   {row.name, {}, row.colour, "Draw " + row.name + " behind the curve and mark where it clashes"},
                   row.strips, press(row.id));
    }
    list.dropTheRest();
    const int bar = y > mostRows_ * kRowHeight ? viewport_.getScrollBarThickness() + 2 : 0;
    list.setSize(kWidth - 2 * kListPad - bar, y);
    repaint();
}

void EQComparePopover::resized() {
    auto area = getLocalBounds().reduced(kListPad);
    area.removeFromTop(kTitleRow);
    area.removeFromBottom(footHeight());
    viewport_.setBounds(area);
    viewport_.setVisible(!model_->channels().tracks.empty());
}

void EQComparePopover::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    const auto bounds = getLocalBounds().toFloat();
    synth::theme::fillPopoverContent(g, *this);

    auto area = getLocalBounds().reduced(kListPad);
    auto title = area.removeFromTop(kTitleRow).reduced(kListPad, 0);
    if (const int ticked = (int)model_->compared().size(); ticked > 0) {
        g.setColour(colors.textMuted);
        g.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f));
        g.drawText(trackCountText(ticked), title.removeFromRight(70), juce::Justification::centredRight, false);
    }
    g.setColour(colors.textPrimary);
    g.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f).boldened());
    g.drawText("Compare with", title, juce::Justification::centredLeft, false);

    if (model_->isPlugin()) {
        auto note = area.removeFromBottom(kNoteHeight);
        g.setColour(colors.border);
        g.fillRect(note.removeFromTop(1));
        drawWrapped(g, kPluginNote, note.reduced(kListPad, 5), 11.0f, colors.textMuted);
    }
    if (model_->channels().tracks.empty()) {
        auto empty = area.reduced(kListPad, 2);
        g.setColour(colors.textPrimary);
        g.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f).boldened());
        g.drawText(kEmptyTitle, empty.removeFromTop(18), juce::Justification::centredLeft, false);
        drawWrapped(g, kEmptyText, empty, 12.0f, colors.textMuted);
    }
}

// On the viewport, which would scroll with these keys instead.
bool EQComparePopover::keyPressed(const juce::KeyPress& key, juce::Component*) {
    const bool home = key == juce::KeyPress::homeKey;
    if (!home && !(key == juce::KeyPress::endKey))
        return false;
    if (const auto rows = getRows(); !rows.empty())
        (home ? rows.front() : rows.back())->grabKeyboardFocus();
    return true;
}

} // namespace synth::ui
