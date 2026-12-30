#include "PlanGroupsView.h"
#include "CardActionRow.h"
#include "EffectMark.h"
#include "UI/Theme/ButtonStyles.h"
#include <cmath>

namespace synth {

namespace {
constexpr int kHeaderHeight = 24;
constexpr int kBlockGap = 6;
constexpr int kRowPadding = 2; // above and below a row's words
constexpr int kIconSize = 16;
constexpr int kIconX = 7;
constexpr int kTextX = kIconX + kIconSize + 6;
constexpr int kTextRight = 9;
constexpr int kFoldHeight = 20;

int textWidth(int width) { return juce::jmax(24, width - kTextX - kTextRight); }
int rowHeight(const PlanRowView& row, int width) { return row.heightFor(textWidth(width)) + 2 * kRowPadding; }
} // namespace

// One kind of change: the tinted box, its count and name, and the dividers between the rows placed inside it.
class PlanGroupsView::Block final : public juce::Component {
public:
    Block(planplace::Effect effect, int count)
        : effect_(effect)
        , count_(count) {
        setComponentID(juce::String("planGroup:") + effectmark::word(effect));
        setTitle(juce::String(effectmark::groupWord(effect)) + ", " + juce::String(count));
    }

    planplace::Effect effect() const { return effect_; }

    void setColours(const synth::theme::Colors& colours) {
        colours_ = colours;
        repaint();
    }

    void setDividers(std::vector<int> ys) {
        dividers_ = std::move(ys);
        repaint();
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }

    void paint(juce::Graphics& g) override {
        const auto box = getLocalBounds().toFloat();
        const auto hue = effectmark::hue(effect_, colours_);
        juce::Path shape;
        shape.addRoundedRectangle(box, 8.0f);
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(shape);
            g.fillAll(colours_.surface.withMultipliedAlpha(0.55f));
            g.setColour(hue.withMultipliedAlpha(0.09f));
            g.fillRect(box.withHeight((float)kHeaderHeight));
            g.setColour(colours_.border);
            for (const int y : dividers_)
                g.fillRect(1, y, getWidth() - 2, 1);
        }
        g.setColour(colours_.border.interpolatedWith(hue, 0.32f));
        g.drawRoundedRectangle(box.reduced(0.5f), 7.5f, 1.0f);

        const int mark = effectmark::countWidth(count_);
        effectmark::paintCount(g, {5.0f, 4.0f, (float)mark, 16.0f}, effect_, count_, colours_);
        g.setColour(colours_.textPrimary);
        g.setFont(juce::Font(11.0f, juce::Font::bold));
        g.drawText(effectmark::groupWord(effect_), juce::Rectangle<int>(mark + 11, 0, getWidth(), kHeaderHeight),
                   juce::Justification::centredLeft, false);
    }

private:
    const planplace::Effect effect_;
    const int count_;
    synth::theme::Colors colours_;
    std::vector<int> dividers_;
};

// What the plan could not do: a warning triangle and the sentence, its "Not done:" in bold.
class PlanGroupsView::NotDoneLine final
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    explicit NotDoneLine(juce::String text)
        : text_(std::move(text)) {
        setComponentID("planNotDone");
        setTitle(text_);
        setTooltip(text_);
    }

    void setColours(const synth::theme::Colors& colours) {
        colours_ = colours;
        repaint();
    }

    int heightFor(int width) const { return juce::roundToInt(std::ceil(layout(width).getHeight())) + 8; }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

    void paint(juce::Graphics& g) override {
        juce::Path triangle;
        triangle.addTriangle(13.0f, 6.0f, 18.8f, 16.0f, 7.2f, 16.0f);
        g.setColour(colours_.warning);
        g.strokePath(triangle, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillRect(12.3f, 9.5f, 1.4f, 3.0f);
        g.fillRect(12.3f, 13.5f, 1.4f, 1.4f);
        const auto words = layout(getWidth());
        words.draw(g, {26.0f, 4.0f, (float)getWidth() - 32.0f, words.getHeight()});
    }

private:
    juce::TextLayout layout(int width) const {
        juce::AttributedString text;
        text.setWordWrap(juce::AttributedString::byWord);
        const int head = text_.indexOfChar(':') + 1;
        text.append(text_.substring(0, head), juce::Font(11.0f, juce::Font::bold), colours_.textPrimary);
        text.append(text_.substring(head), juce::Font(11.0f), colours_.textPrimary);
        juce::TextLayout result;
        result.createLayout(text, (float)juce::jmax(24, width - 32));
        return result;
    }

    const juce::String text_;
    synth::theme::Colors colours_;
};

PlanGroupsView::PlanGroupsView() {
    foldButton_.setComponentID("planFold");
    foldButton_.onClick = [this] { setOpen(!open_); };
    addChildComponent(foldButton_);
}

PlanGroupsView::~PlanGroupsView() = default;

void PlanGroupsView::setRows(const std::vector<PlanChangeRow>& rows, const juce::String& notDone, bool applied) {
    fade_.reset();
    entries_.clear();
    blocks_.clear();
    notDone_.reset();
    entries_.resize(rows.size());
    const bool folds = (int)rows.size() > kFoldOver;
    std::vector<juce::Component*> folded;
    for (const auto effect : {planplace::Effect::added, planplace::Effect::removed, planplace::Effect::changed}) {
        int count = 0;
        for (const auto& row : rows)
            count += row.effect == effect ? 1 : 0;
        if (count == 0)
            continue;
        auto block = std::make_unique<Block>(effect, count);
        addAndMakeVisible(*block);
        int shown = 0;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].effect != effect)
                continue;
            auto& entry = entries_[i];
            entry.row = std::make_unique<PlanRowView>(rows[i], (int)i);
            entry.icon = std::make_unique<synth::ui::StepIconView>();
            entry.icon->setKind(rows[i].kind);
            // Still until Apply, which plays each once in order and settles it into a check.
            entry.icon->setState(applied ? synth::ui::StepIconState::done : synth::ui::StepIconState::still);
            block->addAndMakeVisible(*entry.icon);
            block->addAndMakeVisible(*entry.row);
            entry.folded = folds && effect != planplace::Effect::removed && shown >= kShownPerGroup;
            ++shown;
            if (entry.folded)
                folded.insert(folded.end(), {entry.row.get(), entry.icon.get()});
        }
        blocks_.push_back(std::move(block));
    }
    if (notDone.isNotEmpty()) {
        notDone_ = std::make_unique<NotDoneLine>(notDone);
        addAndMakeVisible(*notDone_);
    }
    foldButton_.setVisible(!folded.empty());
    if (!folded.empty()) {
        fade_ = std::make_unique<synth::ui::FadeVisibility>(std::move(folded));
        fade_->snapTo(open_);
        fade_->onFrame = [this] {
            resized();
            if (onHeightChanged)
                onHeightChanged();
        };
    }
    nameFoldButton();
    setColours(colours_);
    resized();
}

void PlanGroupsView::setOpen(bool open) {
    if (fade_ == nullptr)
        return;
    open_ = open;
    nameFoldButton();
    fade_->setShown(open);
    resized();
    if (onHeightChanged)
        onHeightChanged();
}

void PlanGroupsView::nameFoldButton() {
    const auto text = open_ ? juce::String("Show less") : "Show all " + juce::String(rowCount()) + " changes";
    foldButton_.setButtonText(text);
    foldButton_.setTitle(text);
    foldButton_.setTooltip(open_ ? "Show only the first changes of each kind" : "Show every change of this plan");
}

juce::String PlanGroupsView::spoken() const {
    juce::StringArray parts;
    for (const auto& block : blocks_) {
        parts.add(block->getTitle());
        for (const auto& entry : entries_)
            if (entry.row->getParentComponent() == block.get())
                parts.add(entry.row->spoken());
    }
    if (notDone_ != nullptr)
        parts.add(notDone_->getTitle());
    return parts.joinIntoString("; ");
}

// The folded rows are the last of their block, so a block that is opening or closing only has to cut its own height.
int PlanGroupsView::heightFor(int width) const {
    int height = 0;
    for (const auto& block : blocks_) {
        int shown = kHeaderHeight;
        int folded = 0;
        for (const auto& entry : entries_)
            if (entry.row->getParentComponent() == block.get())
                (entry.folded ? folded : shown) += rowHeight(*entry.row, width);
        height += shown + juce::roundToInt((float)folded * foldShown()) + kBlockGap;
    }
    if (notDone_ != nullptr)
        height += notDone_->heightFor(width) + kBlockGap;
    if (fade_ != nullptr)
        height += kFoldHeight + kBlockGap;
    return height;
}

void PlanGroupsView::resized() {
    const int width = getWidth();
    int y = 0;
    for (const auto& block : blocks_) {
        int rowY = kHeaderHeight;
        int shown = kHeaderHeight;
        int folded = 0;
        std::vector<int> dividers;
        for (const auto& entry : entries_) {
            if (entry.row->getParentComponent() != block.get())
                continue;
            const int h = rowHeight(*entry.row, width);
            if (rowY > kHeaderHeight)
                dividers.push_back(rowY);
            entry.icon->setBounds(kIconX, rowY + kRowPadding + 2, kIconSize, kIconSize);
            entry.row->setBounds(kTextX, rowY + kRowPadding, textWidth(width), h - 2 * kRowPadding);
            rowY += h;
            (entry.folded ? folded : shown) += h;
        }
        const int height = shown + juce::roundToInt((float)folded * foldShown());
        block->setDividers(std::move(dividers));
        block->setBounds(0, y, width, height);
        y += height + kBlockGap;
    }
    if (notDone_ != nullptr) {
        const int height = notDone_->heightFor(width);
        notDone_->setBounds(0, y, width, height);
        y += height + kBlockGap;
    }
    if (fade_ != nullptr)
        foldButton_.setBounds(0, y, juce::jmin(width, synth::ui::cardactions::fitWidth(foldButton_, 8)), kFoldHeight);
}

void PlanGroupsView::setColours(const synth::theme::Colors& colours) {
    colours_ = colours;
    for (auto& block : blocks_)
        block->setColours(colours);
    for (auto& entry : entries_) {
        entry.row->setColours(colours);
        entry.icon->setColour(colours.textMuted);
        entry.icon->setDoneColour(colours.success);
    }
    if (notDone_ != nullptr)
        notDone_->setColours(colours);
    synth::theme::applyOutlinedStyle(foldButton_, colours);
}

} // namespace synth
