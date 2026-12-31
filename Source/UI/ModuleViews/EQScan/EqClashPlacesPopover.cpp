#include "EqClashPlacesPopover.h"
#include "EqClashLane.h"
#include "EqScanText.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kPad = 10;
constexpr int kHeader = 24;
constexpr int kLaneTop = kPad + kHeader + 2;
constexpr int kListGap = 6;
constexpr int kFoot = 26;
constexpr int kBarsColumn = 92;
constexpr int kRowPad = 8;
constexpr int kPlayheadHz = 30;

juce::Font textFont() { return synth::theme::AppLookAndFeel::uiFont(12.0f); }
} // namespace

class EqClashPlacesPopover::Row : public juce::Button {
public:
    Row(int index, const synth::ClashPlace& place, bool current)
        : juce::Button(scanBarsText(place))
        , loudest_(scanLoudestText(place)) {
        setComponentID("eqClashPlace:" + juce::String(index + 1));
        setTitle(scanJumpText(place));
        setTooltip(getTitle());
        setWantsKeyboardFocus(true);
        current_.snapTo(current);
        tellCurrent(current);
    }

    void setCurrent(bool current) {
        current_.setShown(current);
        tellCurrent(current);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto& colors = synth::theme::themeOf(*this).colors;
        const auto ease = ButtonStateEase::update(*this, highlighted, down);
        const auto box = getLocalBounds().toFloat();
        constexpr float kCorner = 4.0f;
        const float current = current_.value();
        g.setColour(colors.accent.withAlpha(0.18f * current));
        g.fillRoundedRectangle(box, kCorner);
        g.setColour(colors.textPrimary.withAlpha(0.09f * ease.hover + 0.06f * ease.press));
        g.fillRoundedRectangle(box, kCorner);
        auto area = getLocalBounds().reduced(kRowPad, 0);
        const auto bars = area.removeFromLeft(kBarsColumn);
        g.setColour(colors.textPrimary);
        g.setFont(textFont().boldened());
        g.drawText(getButtonText(), bars, juce::Justification::centredLeft, true);
        g.setFont(textFont());
        g.setColour(colors.textMuted);
        g.drawText(loudest_, area, juce::Justification::centredLeft, true);
        g.setColour(colors.accent.withMultipliedAlpha(1.0f - current));
        g.drawText("Go", area, juce::Justification::centredRight, false);
        g.setColour(colors.accent.withMultipliedAlpha(current));
        g.drawText("Playing here", area, juce::Justification::centredRight, false);
        paintFocusRing(g, box, *this, kCorner);
    }

private:
    void tellCurrent(bool current) {
        setToggleState(current, juce::dontSendNotification);
        setDescription(current ? loudest_ + ", playing here" : loudest_);
    }

    const juce::String loudest_;
    FadeAmount current_{*this};
};

EqClashPlacesPopover::EqClashPlacesPopover(View view, std::function<void(const synth::ClashPlace&)> goTo,
                                           std::function<double()> playheadBeat)
    : view_(std::move(view))
    , goTo_(std::move(goTo))
    , playheadBeat_(std::move(playheadBeat))
    , lane_(std::make_unique<Lane>(view_)) {
    setComponentID("eqClashPlaces");
    setTitle(view_.track + " and " + view_.edited);
    stale_.snapTo(view_.stale);
    addAndMakeVisible(*lane_);
    viewport_.setViewedComponent(&list_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport_);
    const int count = (int)view_.places.size();
    const int bar = count > kMostRowsShown ? viewport_.getScrollBarThickness() + 2 : 0;
    const int width = kWidth - 2 * kPad - bar;
    for (int i = 0; i < count; ++i) {
        auto row = std::make_unique<Row>(i, view_.places[(size_t)i], view_.current == i);
        row->onClick = [this, i] { go(i); };
        row->setBounds(0, i * kRowHeight, width, kRowHeight);
        list_.addAndMakeVisible(*row);
        rows_.push_back(std::move(row));
    }
    list_.setSize(width, count * kRowHeight);
    arrows_.watchViewport(viewport_);
    viewport_.addKeyListener(this);
    setSize(kWidth, kLaneTop + lane_->heightNeeded() + kListGap + juce::jmin(count, kMostRowsShown) * kRowHeight +
                        kListGap + kFoot + kPad);
    timerCallback();
    startTimerHz(kPlayheadHz); // until the popover starts to leave
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        into.setProperty("title", getTitle());
        into.setProperty("places", (int)view_.places.size());
        into.setProperty("bars", view_.places.empty() ? juce::String() : scanBarsText(view_.places.front()));
        into.setProperty("current", view_.current.value_or(-1) + 1);
        into.setProperty("focused", focusedRow() + 1);
        into.setProperty("stale", view_.stale);
        into.setProperty("scrolls", list_.getHeight() > viewport_.getHeight());
        into.setProperty("scrollY", viewport_.getViewPositionY());
        into.setProperty("playheadX", lane_->getPlayheadX());
        into.setProperty("note", getFootNote());
    });
}

EqClashPlacesPopover::~EqClashPlacesPopover() {
    stopTimer();
    viewport_.removeKeyListener(this);
}

void EqClashPlacesPopover::update(const juce::String& track, const juce::String& edited, std::optional<int> current,
                                  bool stale) {
    if (track == view_.track && edited == view_.edited && current == view_.current && stale == view_.stale)
        return;
    view_.track = track;
    view_.edited = edited;
    view_.current = current;
    view_.stale = stale;
    setTitle(track + " and " + edited);
    for (size_t i = 0; i < rows_.size(); ++i)
        rows_[i]->setCurrent(current == (int)i);
    lane_->viewChanged();
    stale_.setShown(stale);
    repaint();
}

void EqClashPlacesPopover::onPopoverLeaving() {
    stopTimer();
    if (onLeaving)
        onLeaving();
}

void EqClashPlacesPopover::timerCallback() {
    if (playheadBeat_)
        lane_->setPlayhead(playheadBeat_());
}

// A copy: going there may close this.
void EqClashPlacesPopover::go(int index) {
    const auto place = view_.places[(size_t)index];
    const auto goTo = goTo_;
    if (goTo)
        goTo(place);
}

int EqClashPlacesPopover::focusedRow() const {
    for (size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i]->hasKeyboardFocus(false))
            return (int)i;
    return -1;
}

// From the place it was last sent to; before the first jump, to the row the keys are on.
void EqClashPlacesPopover::step(int direction) {
    const int last = (int)rows_.size() - 1;
    const int to = view_.current.has_value() ? juce::jlimit(0, last, *view_.current + direction)
                                             : juce::jlimit(0, last, focusedRow());
    rows_[(size_t)to]->grabKeyboardFocus();
    if (view_.current != to)
        go(to);
}

std::vector<juce::Button*> EqClashPlacesPopover::getRows() const {
    std::vector<juce::Button*> rows;
    for (const auto& row : rows_)
        rows.push_back(row.get());
    return rows;
}

void EqClashPlacesPopover::focusFirstRow() {
    if (!rows_.empty())
        rows_[(size_t)view_.current.value_or(0)]->grabKeyboardFocus();
}

void EqClashPlacesPopover::resized() {
    lane_->setBounds(kPad, kLaneTop, getWidth() - 2 * kPad, lane_->heightNeeded());
    viewport_.setBounds(
        getLocalBounds().reduced(kPad).withTop(lane_->getBottom() + kListGap).withTrimmedBottom(kFoot + kListGap));
}

juce::String EqClashPlacesPopover::footNote(bool stale) {
    if (stale)
        return "The song changed since the scan, so these places may be out of date.";
    return juce::String::fromUTF8("A click moves the playhead there and loops those bars. "
                                  "\xE2\x86\x90 \xE2\x86\x92 step through them.");
}

void EqClashPlacesPopover::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    synth::theme::fillPopoverContent(g, *this);
    auto header = getLocalBounds().reduced(kPad).removeFromTop(kHeader);
    const auto small = synth::theme::AppLookAndFeel::uiFont(11.0f);
    const auto count = scanPlacesText((int)view_.places.size());
    g.setColour(colors.textMuted);
    g.setFont(small);
    g.drawText(count, header.removeFromRight(juce::GlyphArrangement::getStringWidthInt(small, count) + 2),
               juce::Justification::centredRight, false);
    header.removeFromRight(kRowPad);
    g.setColour(colors.textPrimary);
    g.setFont(synth::theme::AppLookAndFeel::uiFont(12.5f).boldened());
    g.drawText(view_.track + " and " + view_.edited, header, juce::Justification::centredLeft, true);

    // One set of words leaves before the other comes, so they never lie over each other.
    const float mix = 2.0f * stale_.value() - 1.0f;
    g.setColour(colors.textMuted.withMultipliedAlpha(std::abs(mix)));
    g.setFont(small);
    g.drawFittedText(footNote(mix > 0.0f), getLocalBounds().reduced(kPad).removeFromBottom(kFoot),
                     juce::Justification::topLeft, 2, 1.0f);
}

// On the viewport, which would scroll with these keys instead.
bool EqClashPlacesPopover::keyPressed(const juce::KeyPress& key, juce::Component*) {
    if (key.getModifiers().isAnyModifierKeyDown() || rows_.empty())
        return false;
    const bool home = key.isKeyCode(juce::KeyPress::homeKey);
    if (home || key.isKeyCode(juce::KeyPress::endKey)) {
        (home ? rows_.front() : rows_.back())->grabKeyboardFocus();
        return true;
    }
    const bool left = key.isKeyCode(juce::KeyPress::leftKey);
    if (!left && !key.isKeyCode(juce::KeyPress::rightKey))
        return false;
    step(left ? -1 : 1);
    return true;
}

bool EqClashPlacesPopover::keyPressed(const juce::KeyPress& key) {
    return key != juce::KeyPress::escapeKey && onKey && onKey(key);
}

} // namespace synth::ui
