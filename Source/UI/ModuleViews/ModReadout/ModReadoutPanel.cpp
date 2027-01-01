#include "ModReadoutPanel.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kValueWidth = 70;
constexpr int kBarWidth = 72;
constexpr int kBarHeight = 6;
constexpr int kGap = 8;
constexpr float kRestingAlpha = 0.5f;
} // namespace

class ModReadoutPanel::Row final : public juce::Button {
public:
    Row(ModReadoutPanel& panel, const ModReadoutRow& row)
        : juce::Button(row.name)
        , panel_(panel)
        , row_(row) {
        setComponentID("modReadoutRow");
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        onClick = [this] {
            if (panel_.onRowChosen)
                panel_.onRowChosen(row_.card);
        };
        apply(row);
    }

    // The words a screen reader gets follow the drawn ones; the tip says what else adds to the value.
    bool apply(const ModReadoutRow& row) {
        const bool changed = row.name != row_.name || row.value != row_.value || row.position != row_.position ||
                             row.low != row_.low || row.high != row_.high || row.resting != row_.resting ||
                             row.otherCables != row_.otherCables;
        row_ = row;
        setTitle(row.name + ", " + row.value + (row.resting ? ", resting" : ""));
        const auto others = modReadoutOtherCablesText(row.otherCables);
        setTooltip(others.isEmpty() ? juce::String("Show this knob on the canvas") : row.name + " " + others);
        if (changed)
            repaint();
        return changed;
    }

    const ModReadoutRow& row() const noexcept { return row_; }

    bool keyPressed(const juce::KeyPress& key) override {
        const int step = key == juce::KeyPress::downKey ? 1 : key == juce::KeyPress::upKey ? -1 : 0;
        if (step == 0)
            return juce::Button::keyPressed(key);
        panel_.focusRow(*this, step);
        return true;
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto& theme = synth::theme::themeOf(*this);
        const auto& colours = theme.colors;
        const auto bounds = getLocalBounds().toFloat();
        if (highlighted || down) {
            g.setColour(colours.accent.withAlpha(0.12f));
            g.fillRoundedRectangle(bounds, theme.metrics.cornerRadius);
        }
        const float alpha = row_.resting ? kRestingAlpha : 1.0f;
        auto area = getLocalBounds().reduced(6, 0);
        g.setColour(colours.textPrimary.withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(theme.type.monoFamily, 12.0f, juce::Font::plain)));
        g.drawText(row_.value, area.removeFromRight(kValueWidth), juce::Justification::centredRight, false);
        area.removeFromRight(kGap);

        const auto bar =
            area.removeFromRight(kBarWidth).toFloat().withSizeKeepingCentre((float)kBarWidth, (float)kBarHeight);
        area.removeFromRight(kGap);
        g.setColour(colours.bg0);
        g.fillRoundedRectangle(bar, bar.getHeight() * 0.5f);
        const float from = bar.getX() + bar.getWidth() * row_.low;
        const float to = bar.getX() + bar.getWidth() * row_.high;
        g.setColour(colours.modRingPositive.withMultipliedAlpha(0.4f * alpha));
        g.fillRoundedRectangle({from, bar.getY(), juce::jmax(0.0f, to - from), bar.getHeight()},
                               bar.getHeight() * 0.5f);
        g.setColour(colours.textPrimary.withMultipliedAlpha(alpha));
        g.fillRect(juce::Rectangle<float>(3.0f, bar.getHeight() + 4.0f)
                       .withCentre({bar.getX() + 1.5f + (bar.getWidth() - 3.0f) * row_.position, bar.getCentreY()}));

        g.setColour(colours.textPrimary.withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        g.drawText(row_.name, area, juce::Justification::centredLeft, true);
        paintFocusRing(g, bounds, *this, theme.metrics.cornerRadius);
    }

private:
    ModReadoutPanel& panel_;
    ModReadoutRow row_;
};

ModReadoutPanel::ModReadoutPanel(const juce::String& sourceTitle)
    : title_(sourceTitle + " moves") {
    setComponentID("modReadoutPanel");
    setTitle("What " + (sourceTitle == "This cable" ? juce::String("this cable") : sourceTitle) + " moves");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    rowsFade_.repaintArea = [this] { return getLocalBounds(); };
    rowsFade_.onFrame = [this] {
        for (auto& button : buttons_)
            button->setAlpha(rowsFade_.value());
    };
    rowsFade_.snapTo(true);
    pump_ = std::make_unique<MotionFramePump>(*this);
    pump_->onFrame = [this] {
        const auto now = read ? read() : std::vector<ModReadoutRow>();
        return !now.empty() && setRows(now); // no rows left: the tick closes the panel
    };
    setSize(kWidth, kPadTop + kTitleHeight + kPadBottom);
}

ModReadoutPanel::~ModReadoutPanel() = default;

void ModReadoutPanel::follow() { pump_->start(); }

bool ModReadoutPanel::setRows(const std::vector<ModReadoutRow>& rows) {
    bool sameKnobs = rows.size() == rows_.size();
    for (size_t i = 0; sameKnobs && i < rows.size(); ++i)
        sameKnobs = rows[i].card == rows_[i].card && rows[i].destChannel == rows_[i].destChannel;
    const bool first = rows_.empty();
    rows_ = rows;
    if (sameKnobs) {
        bool changed = false;
        for (size_t i = 0; i < rows.size(); ++i)
            changed = buttons_[i]->apply(rows[i]) || changed;
        return changed;
    }
    const bool hadFocus = hasKeyboardFocus(true);
    buttons_.clear();
    for (const auto& row : rows) {
        buttons_.push_back(std::make_unique<Row>(*this, row));
        addAndMakeVisible(*buttons_.back());
    }
    setSize(kWidth, kPadTop + kTitleHeight + kRowHeight * (int)rows.size() + kPadBottom);
    resized();
    if (!first) { // knobs came or went while open: the new set fades in
        rowsFade_.snapTo(false);
        rowsFade_.setShown(true);
    }
    if (hadFocus)
        focusFirstRow();
    return true;
}

juce::Button& ModReadoutPanel::rowButton(int index) { return *buttons_.at((size_t)index); }

void ModReadoutPanel::focusFirstRow() {
    if (!buttons_.empty())
        buttons_.front()->grabKeyboardFocus();
}

void ModReadoutPanel::focusRow(const juce::Button& from, int step) {
    const int count = (int)buttons_.size();
    for (int i = 0; i < count; ++i)
        if (buttons_[(size_t)i].get() == &from)
            return buttons_[(size_t)((i + step + count) % count)]->grabKeyboardFocus();
}

bool ModReadoutPanel::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey || !onDismiss)
        return false;
    onDismiss();
    return true;
}

void ModReadoutPanel::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.textMuted);
    g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    g.drawText(title_, juce::Rectangle<int>(kPadX + 6, kPadTop, getWidth() - 2 * kPadX - 12, kTitleHeight),
               juce::Justification::centredLeft, true);
}

void ModReadoutPanel::resized() {
    int y = kPadTop + kTitleHeight;
    for (auto& button : buttons_) {
        button->setBounds(kPadX, y, getWidth() - 2 * kPadX, kRowHeight);
        y += kRowHeight;
    }
}

void ModReadoutPanel::addTestModeState(juce::DynamicObject& into) const {
    juce::StringArray lines;
    for (const auto& row : rows_)
        lines.add(row.name + "=" + row.value + (row.resting ? " (resting)" : ""));
    into.setProperty("title", title_);
    into.setProperty("rows", lines.joinIntoString("; "));
    into.setProperty("rowCount", (int)rows_.size());
}

} // namespace synth::ui
