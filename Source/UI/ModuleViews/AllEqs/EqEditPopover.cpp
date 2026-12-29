#include "EqEditPopover.h"

#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Mixer/MixerEqThumbnail.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kPad = 6;
constexpr int kTitleRow = 24;
constexpr int kTickColumn = 12;
constexpr int kRowDot = 8;
constexpr int kGap = 8;
constexpr int kCurveWidth = 46;
} // namespace

class EqEditPopover::Row : public juce::Button {
public:
    explicit Row(Entry entry)
        : juce::Button(entry.name)
        , entry_(std::move(entry)) {
        setComponentID("eqEditRow:" + entry_.name);
        setTitle(entry_.current ? "Editing " + entry_.name : "Edit " + entry_.name);
        setTooltip(getTitle());
        setWantsKeyboardFocus(true);
        curve_.setLineStyle(true);
        curve_.setAccessible(false);
        curve_.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(curve_);
        if (entry_.node != nullptr)
            curve_.setEqProcessor(entry_.node->getProcessor());
        curve_.setCurrent(entry_.current, false);
    }
    ~Row() override { letGo(); }

    void letGo() {
        curve_.setEqProcessor(nullptr);
        entry_.node = nullptr;
    }
    const Entry& entry() const noexcept { return entry_; }

    void resized() override { curve_.setBounds(getLocalBounds().removeFromRight(kCurveWidth).reduced(0, 3)); }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto& theme = synth::theme::themeOf(*this);
        const auto& colors = theme.colors;
        const auto ease = ButtonStateEase::update(*this, highlighted, down);
        const auto box = getLocalBounds().toFloat();
        constexpr float kCorner = 4.0f;
        if (entry_.current) {
            g.setColour(colors.accent.withAlpha(0.18f));
            g.fillRoundedRectangle(box, kCorner);
        }
        g.setColour(colors.textPrimary.withAlpha(0.09f * ease.hover + 0.06f * ease.press));
        g.fillRoundedRectangle(box, kCorner);
        auto area = getLocalBounds().reduced(kGap, 0).withTrimmedRight(kCurveWidth);
        const auto tick = area.removeFromLeft(kTickColumn).toFloat();
        if (entry_.current) {
            juce::Path mark;
            const auto at = tick.withSizeKeepingCentre(9.0f, 7.0f);
            mark.startNewSubPath(at.getX(), at.getCentreY());
            mark.lineTo(at.getX() + 3.0f, at.getBottom());
            mark.lineTo(at.getRight(), at.getY());
            g.setColour(colors.accent);
            g.strokePath(mark, juce::PathStrokeType(1.6f));
        }
        area.removeFromLeft(kGap);
        g.setColour(entry_.colour);
        g.fillEllipse(area.removeFromLeft(kRowDot).toFloat().withSizeKeepingCentre((float)kRowDot, (float)kRowDot));
        area.removeFromLeft(kGap);
        g.setColour(colors.textPrimary);
        const auto font = synth::theme::AppLookAndFeel::uiFont(12.5f);
        g.setFont(entry_.current ? font.boldened() : font);
        g.drawText(entry_.name, area, juce::Justification::centredLeft, true);
        paintFocusRing(g, box, *this, kCorner);
    }

private:
    Entry entry_;
    MixerEqThumbnail curve_;
};

EqEditPopover::EqEditPopover(std::vector<Entry> entries, std::function<void(const juce::String&)> onPick) {
    setComponentID("eqEditList");
    setTitle("Edit");
    viewport_.setViewedComponent(&list_, false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);
    int y = 0;
    for (auto& entry : entries) {
        auto row = std::make_unique<Row>(std::move(entry));
        // By value: picking closes this.
        row->onClick = [onPick, eq = row->entry().eq] {
            const auto pick = onPick;
            const auto wanted = eq;
            pick(wanted);
        };
        row->setBounds(0, y, kWidth - 2 * kPad, kRowHeight);
        list_.addAndMakeVisible(*row);
        rows_.push_back(std::move(row));
        y += kRowHeight;
    }
    const int bar = y > kMostRowsShown * kRowHeight ? viewport_.getScrollBarThickness() + 2 : 0;
    for (auto& row : rows_)
        row->setSize(kWidth - 2 * kPad - bar, kRowHeight);
    list_.setSize(kWidth - 2 * kPad - bar, y);
    arrows_.watchViewport(viewport_);
    viewport_.addKeyListener(this);
    setSize(kWidth, 2 * kPad + kTitleRow + juce::jmin(y, kMostRowsShown * kRowHeight));
}

EqEditPopover::~EqEditPopover() { viewport_.removeKeyListener(this); }

void EqEditPopover::letGo() {
    for (auto& row : rows_)
        row->letGo();
}

std::vector<juce::Button*> EqEditPopover::getRows() const {
    std::vector<juce::Button*> rows;
    for (const auto& row : rows_)
        rows.push_back(row.get());
    return rows;
}

void EqEditPopover::focusCurrentRow() {
    for (const auto& row : rows_)
        if (row->entry().current) {
            row->grabKeyboardFocus();
            return;
        }
    if (!rows_.empty())
        rows_.front()->grabKeyboardFocus();
}

void EqEditPopover::resized() { viewport_.setBounds(getLocalBounds().reduced(kPad).withTrimmedTop(kTitleRow)); }

void EqEditPopover::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    synth::theme::fillPopoverContent(g, *this);
    auto title = getLocalBounds().reduced(kPad).removeFromTop(kTitleRow).reduced(kPad, 0);
    const int count = (int)rows_.size();
    g.setColour(colors.textMuted);
    g.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f));
    g.drawText(juce::String(count) + (count == 1 ? " EQ" : " EQs"), title.removeFromRight(70),
               juce::Justification::centredRight, false);
    g.setColour(colors.textPrimary);
    g.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f).boldened());
    g.drawText("Edit", title, juce::Justification::centredLeft, false);
}

// On the viewport, which would scroll with these keys instead.
bool EqEditPopover::keyPressed(const juce::KeyPress& key, juce::Component*) {
    const bool home = key == juce::KeyPress::homeKey;
    if ((!home && !(key == juce::KeyPress::endKey)) || rows_.empty())
        return onKey && onKey(key);
    (home ? rows_.front() : rows_.back())->grabKeyboardFocus();
    return true;
}

} // namespace synth::ui
