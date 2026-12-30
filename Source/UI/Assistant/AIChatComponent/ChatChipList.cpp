#include "ChatChipList.h"
#include "ChatChipGroups.h"
#include "UI/Layout/FadeOutPicture.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include "WordReplyButtons.h"

namespace synth {

// Concern: the list's rows, their keys and lighting, and the glide when one leaves.

namespace {
constexpr int kPadX = 8, kPadY = 6;
constexpr int kHeadingHeight = 16;
constexpr int kRowHeight = 22;
constexpr int kGlyph = 12;
constexpr int kRemoveSize = 18;
constexpr int kFooterGap = 4;
constexpr float kSmallFont = 11.0f;
} // namespace

class ChatChipList::Row : public juce::Button {
public:
    explicit Row(const Item& it)
        : juce::Button(it.name)
        , item(it) {
        setComponentID("aiChipListRow");
        setWantsKeyboardFocus(true);
        close = makeWordReplyButton(WordReplyButtonKind::Remove);
        close->setComponentID("aiChipListRemove");
        close->setWantsKeyboardFocus(true);
        addAndMakeVisible(*close);
        set(it);
    }
    void set(const Item& it) {
        item = it;
        setButtonText(it.name);
        setTitle(it.name);
        setTooltip(it.name);
        close->setTitle("Remove " + it.name);
        close->setTooltip("Remove " + it.name + " from the message");
        repaint();
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool) override {
        const auto& theme = synth::theme::themeOf(*this);
        auto area = getLocalBounds();
        if (highlighted || hasKeyboardFocus(true)) {
            g.setColour(theme.colors.textPrimary.withAlpha(0.08f));
            g.fillRoundedRectangle(area.toFloat(), theme.metrics.pillRadius);
        }
        chipgroups::paintMark(g, item.kind,
                              area.removeFromLeft(kGlyph + 4).withSizeKeepingCentre(kGlyph, kGlyph).toFloat(),
                              theme.colors);
        area.removeFromLeft(4);
        area.removeFromRight(kRemoveSize + 4);
        g.setColour(theme.colors.textPrimary);
        g.setFont(juce::Font(juce::FontOptions(synth::theme::kChipFontHeight)));
        g.drawText(item.name, area, juce::Justification::centredLeft, true);
        synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, theme.metrics.pillRadius);
    }
    void resized() override {
        close->setBounds(getLocalBounds().removeFromRight(kRemoveSize).withSizeKeepingCentre(kRemoveSize, kRemoveSize));
    }
    void focusGained(FocusChangeType) override { touched(); }
    void focusLost(FocusChangeType) override { touched(); }
    void focusOfChildComponentChanged(FocusChangeType) override { touched(); }
    void mouseEnter(const juce::MouseEvent& e) override {
        juce::Button::mouseEnter(e);
        over = true;
        touched();
    }
    void mouseExit(const juce::MouseEvent& e) override {
        juce::Button::mouseExit(e);
        over = false;
        touched();
    }
    bool isTouched() const { return over || hasKeyboardFocus(true); }
    void touched() {
        repaint();
        if (onTouched)
            onTouched();
    }

    Item item;
    std::unique_ptr<juce::Button> close;
    std::function<void()> onTouched;
    bool over = false;
    int from = 0, to = -1; // its y before and after a change; -1: not placed yet
};

ChatChipList::ChatChipList() {
    setComponentID("aiChipList");
    setTitle("Added to the message");
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    removeAll_ = std::make_unique<juce::TextButton>("Remove all");
    removeAll_->setComponentID("aiChipListRemoveAll");
    removeAll_->setTitle("Remove all");
    removeAll_->setTooltip("Remove everything added to the message");
    removeAll_->onClick = [this] {
        if (onRemoveAll)
            onRemoveAll();
    };
    addAndMakeVisible(*removeAll_);
    lookAndFeelChanged();
}

ChatChipList::~ChatChipList() {
    glide_.stop(updater_);
    if (lit_.isNotEmpty() && onLit)
        onLit({});
    for (auto& row : rows_) {
        row->onTouched = nullptr;
        row->close->onStateChange = nullptr;
    }
}

int ChatChipList::count() const { return (int)rows_.size(); }
juce::Button& ChatChipList::row(int index) { return *rows_[(size_t)index]; }
juce::Button& ChatChipList::removeButton(int index) { return *rows_[(size_t)index]->close; }
juce::Button& ChatChipList::removeAllButton() { return *removeAll_; }

juce::String ChatChipList::texts() const {
    juce::StringArray all;
    for (const auto& row : rows_)
        all.add(row->item.name);
    return all.joinIntoString(" | ");
}

int ChatChipList::indexOfFocus() const {
    for (int i = 0; i < count(); ++i)
        if (rows_[(size_t)i]->hasKeyboardFocus(true))
            return i;
    return -1;
}

void ChatChipList::focusItem(const juce::String& key) {
    wanted_ = key;
    if (rows_.empty())
        return;
    auto* target = rows_.front().get();
    for (auto& row : rows_)
        if (row->item.key == key) {
            target = row.get();
            break;
        }
    if (target->isShowing())
        target->grabKeyboardFocus();
}

void ChatChipList::visibilityChanged() {
    if (!isShowing())
        return;
    // The popover's window takes the keys as it opens; the row asks once that has happened.
    juce::MessageManager::callAsync([self = juce::Component::SafePointer<ChatChipList>(this)] {
        if (self != nullptr)
            self->focusItem(self->wanted_);
    });
}

void ChatChipList::setItems(const std::vector<Item>& items) {
    const int focused = indexOfFocus();
    const int heightBefore = getHeight();
    std::erase_if(leaving_, [](const auto& ghost) { return !ghost->isPlaying(); });
    std::vector<std::unique_ptr<Row>> next;
    for (const auto& item : items) {
        const auto was = std::find_if(rows_.begin(), rows_.end(),
                                      [&](const auto& row) { return row != nullptr && row->item.key == item.key; });
        if (was != rows_.end()) {
            (*was)->set(item);
            next.push_back(std::move(*was));
            continue;
        }
        auto row = std::make_unique<Row>(item);
        auto* raw = row.get();
        raw->onTouched = [this] { relight(); };
        raw->close->onClick = [this, key = item.key] {
            if (onRemove)
                onRemove(key);
        };
        addAndMakeVisible(*raw);
        next.push_back(std::move(row));
    }
    bool removed = false;
    auto old = std::move(rows_);
    rows_ = std::move(next);
    for (auto& row : old) {
        if (row == nullptr)
            continue;
        row->onTouched = nullptr;
        auto ghost = std::make_unique<synth::ui::FadeOutPicture>();
        addChildComponent(*ghost);
        ghost->capture(*row);
        if (ghost->play()) {
            leaving_.push_back(std::move(ghost));
            removed = true;
        }
    }
    // The keys move before the row that had them is destroyed, so no other component is handed them first.
    if (focused >= 0 && indexOfFocus() < 0 && !rows_.empty()) {
        auto& target = *rows_[(size_t)juce::jmin(focused, count() - 1)];
        if (target.isShowing())
            target.grabKeyboardFocus();
    }
    old.clear();
    relight();

    const int height = place();
    glide_.stop(updater_);
    const double ms = synth::ui::motionMs(synth::ui::FadeVisibility::kFadeInMs, synth::ui::FadeVisibility::kReducedMs);
    if (heightBefore <= 0 || synth::ui::prefersReducedMotion() || ms <= 0.0 ||
        !synth::ui::FadeVisibility::canAnimateIn(getParentComponent())) {
        apply(1.0f);
        setSize(kWidth, height);
        resized();
        return;
    }
    apply(0.0f);
    // A leaving row has faded before its neighbours close up, so its words never sit over theirs.
    const double wait = removed ? synth::ui::FadeVisibility::kFadeOutMs : 0.0;
    glide_.start(
        updater_, wait + ms,
        [wait, ms](float t) {
            return synth::ui::easeOutCubic(juce::jlimit(0.0f, 1.0f, (float)((t * (wait + ms) - wait) / ms)));
        },
        [this, heightBefore, height](float t) {
            setSize(kWidth, heightBefore + juce::roundToInt((float)(height - heightBefore) * t));
            apply(t);
        },
        [this, height] {
            setSize(kWidth, height);
            apply(1.0f);
        });
}

// A heading glides from where it stands to right over the first row of its kind, never jumping onto a leaving row.
int ChatChipList::place() {
    int y = kPadY;
    auto old = std::move(headings_);
    headings_.clear();
    juce::String heading;
    for (auto& row : rows_) {
        const auto own = chipgroups::heading(chipgroups::groupKind(row->item.kind));
        if (own != heading) {
            heading = own;
            const auto was = std::find_if(
                old.begin(), old.end(), [&](const auto& h) { return h.label != nullptr && h.label->getText() == own; });
            Heading next;
            if (was != old.end()) {
                next.label = std::move(was->label);
            } else {
                next.label = std::make_unique<juce::Label>(juce::String(), own);
                next.label->setComponentID("aiChipListHeading");
                next.label->setFont(juce::Font(juce::FontOptions(kSmallFont)));
                next.label->setInterceptsMouseClicks(false, false);
                addAndMakeVisible(*next.label);
            }
            next.label->setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
            next.to = y;
            next.from = was != old.end() ? next.label->getY() : y;
            headings_.push_back(std::move(next));
            y += kHeadingHeight;
        }
        row->from = row->to < 0 ? y : row->getY();
        row->to = y;
        y += kRowHeight;
    }
    for (auto& gone : old) {
        if (gone.label == nullptr)
            continue;
        auto ghost = std::make_unique<synth::ui::FadeOutPicture>();
        addChildComponent(*ghost);
        ghost->capture(*gone.label);
        if (ghost->play())
            leaving_.push_back(std::move(ghost));
    }
    return y + kFooterGap + kRowHeight + kPadY;
}

void ChatChipList::apply(float progress) {
    for (auto& row : rows_)
        row->setBounds(kPadX, row->from + juce::roundToInt((float)(row->to - row->from) * progress), kWidth - 2 * kPadX,
                       kRowHeight);
    for (auto& heading : headings_)
        heading.label->setBounds(kPadX, heading.from + juce::roundToInt((float)(heading.to - heading.from) * progress),
                                 kWidth - 2 * kPadX, kHeadingHeight);
}

void ChatChipList::resized() {
    const int width = 90;
    removeAll_->setBounds(getWidth() - kPadX - width, getHeight() - kPadY - kRowHeight, width, kRowHeight);
}

void ChatChipList::lookAndFeelChanged() {
    synth::theme::applyOutlinedStyle(*removeAll_, synth::theme::themeOf(*this).colors);
}

bool ChatChipList::keyPressed(const juce::KeyPress& key) {
    const int at = indexOfFocus();
    const bool down = key == juce::KeyPress::downKey;
    if (down || key == juce::KeyPress::upKey) {
        const bool onFooter = removeAll_->hasKeyboardFocus(true);
        if (onFooter && !down && !rows_.empty())
            rows_.back()->grabKeyboardFocus();
        else if (at >= 0 && down && at == count() - 1)
            removeAll_->grabKeyboardFocus();
        else if (at >= 0 && juce::isPositiveAndBelow(at + (down ? 1 : -1), count()))
            rows_[(size_t)(at + (down ? 1 : -1))]->grabKeyboardFocus();
        return true;
    }
    if (at >= 0 && (key == juce::KeyPress::backspaceKey || key == juce::KeyPress::deleteKey)) {
        if (onRemove)
            onRemove(juce::String(rows_[(size_t)at]->item.key));
        return true;
    }
    return false;
}

void ChatChipList::relight() {
    juce::String now;
    for (auto& row : rows_)
        if (row != nullptr && row->isTouched()) {
            now = row->item.key;
            break;
        }
    if (now == lit_)
        return;
    lit_ = now;
    if (onLit)
        onLit(now);
}

} // namespace synth
