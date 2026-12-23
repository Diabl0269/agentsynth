#include "ChatChipRow.h"
#include "CardActionRow.h"
#include "ChipWordsButton.h"
#include "UI/Layout/FadeOutPicture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include "WordReplyButtons.h"

namespace synth {

// Concern: the chips' look, their keys and their motion. The chat decides which chips exist and where each goes.

namespace {
constexpr int kTextPad = 8;
constexpr float kGlyphSize = 12.0f;
constexpr float kBadgeSize = 14.0f;
} // namespace

/** A chip that says when the pointer or the keys are on it, and draws its row's glyph. */
class ChatChipRow::ChipButton : public ChipWordsButton {
public:
    std::function<void()> onTouchChanged;
    std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> glyph;
    int badge = 0;
    bool touched() const { return over_ || hasKeyboardFocus(false); }
    void setOver(bool over) {
        over_ = over;
        if (onTouchChanged)
            onTouchChanged();
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        ChipWordsButton::paintButton(g, highlighted, down);
        if (badge > 0) {
            paintBadge(g);
        } else if (glyph)
            glyph(g, {6.0f, (static_cast<float>(getHeight()) - kGlyphSize) * 0.5f, kGlyphSize, kGlyphSize},
                  synth::theme::themeOf(*this).colors.textPrimary);
    }

private:
    // The number as a round accent token, in the glyph's place.
    void paintBadge(juce::Graphics& g) const {
        const auto& colours = synth::theme::themeOf(*this).colors;
        const juce::Rectangle<float> box(6.0f, (static_cast<float>(getHeight()) - kBadgeSize) * 0.5f, kBadgeSize,
                                         kBadgeSize);
        g.setColour(colours.accent);
        g.fillEllipse(box);
        g.setColour(colours.bg0);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText(juce::String(badge), box, juce::Justification::centred, false);
    }
    void mouseEnter(const juce::MouseEvent& e) override {
        juce::TextButton::mouseEnter(e);
        setOver(true);
    }
    void mouseExit(const juce::MouseEvent& e) override {
        juce::TextButton::mouseExit(e);
        setOver(false);
    }
    void focusGained(FocusChangeType t) override {
        juce::TextButton::focusGained(t);
        if (onTouchChanged)
            onTouchChanged();
    }
    void focusLost(FocusChangeType t) override {
        juce::TextButton::focusLost(t);
        if (onTouchChanged)
            onTouchChanged();
    }
    bool over_ = false;
};

struct ChatChipRow::Chip {
    explicit Chip(std::function<void()> remove)
        : keys(std::move(remove)) {}
    ChipButton button;
    juce::String full;   // the whole words; the button shows them cut to fit
    juce::String brief;  // the words without their type prefix, shown instead of `full` when it has to be cut
    bool always = false; // Entry::always
    std::unique_ptr<juce::Button> close = makeWordReplyButton(WordReplyButtonKind::Remove);
    ChipRemoveKeys keys;
    bool closeOver = false;
    // Where the flow puts the chip (empty: not drawn), and where and how faint it was when that last changed.
    juce::Rectangle<int> to, from;
    float fromAlpha = 1.0f;
    juce::Rectangle<int> at(float t) const {
        const auto mix = [t](int a, int b) { return a + juce::roundToInt(static_cast<float>(b - a) * t); };
        return {mix(from.getX(), to.getX()), mix(from.getY(), to.getY()), mix(from.getWidth(), to.getWidth()),
                mix(from.getHeight(), to.getHeight())};
    }
    float alphaAt(float t) const { return fromAlpha + (1.0f - fromAlpha) * t; }
    bool touched() const { return button.touched() || closeOver || close->hasKeyboardFocus(false); }
};

ChatChipRow::ChatChipRow(Look look)
    : look_(std::move(look)) {
    setComponentID(look_.rowId);
    setTitle(look_.rowTitle);
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setInterceptsMouseClicks(false, true);
    more_.setComponentID(look_.moreId);
    more_.setJustificationType(juce::Justification::centredLeft);
    more_.setInterceptsMouseClicks(false, false);
    addChildComponent(more_);
    moreFade_.snapTo(false);
    fade_.onFrame = [this] {
        resized();
        if (onLayoutChanged)
            onLayoutChanged();
    };
    setVisible(false);
}

ChatChipRow::~ChatChipRow() {
    changeAnim_.stop(updater_);
    dropChips();
}

void ChatChipRow::dropChips() {
    // Deleting the chip that holds the keys hands them to a sibling, whose focus and hover callbacks walk chips_: take
    // the chips out of chips_ and quiet them first, so nothing walks a chip that is being destroyed.
    auto old = std::move(chips_);
    chips_.clear();
    lit_ = -1;
    for (auto& chip : old) {
        chip->button.removeKeyListener(&chip->keys);
        chip->close->removeKeyListener(&chip->keys);
        chip->button.onTouchChanged = nullptr;
        chip->close->onStateChange = nullptr;
    }
    old.clear();
}

void ChatChipRow::apply(Chip& chip, const Entry& entry) {
    chip.full = entry.text;
    chip.brief = entry.shortText;
    chip.button.setTitle(entry.title);
    chip.button.setTooltip(entry.tooltip);
    chip.button.badge = entry.badge;
    chip.always = entry.always;
    chip.button.repaint();
}

void ChatChipRow::setEntries(const std::vector<Entry>& entries) {
    const bool wasShown = isShown();
    if (entries.size() == chips_.size() && !chips_.empty()) {
        // The same chips with other words (a selection that changed): change them in place, so a chip holding the keys
        // keeps them and nothing fades.
        for (size_t i = 0; i < entries.size(); ++i)
            apply(*chips_[i], entries[i]);
        resized();
        return;
    }
    // A chip that stays (the same words) carries its drawn place over, so it moves from there instead of arriving; one
    // that goes leaves a picture of itself.
    struct Was {
        juce::String text, label;
        juce::Rectangle<int> at;
        float alpha;
    };
    std::vector<Was> before;
    std::vector<bool> stays(chips_.size(), false);
    for (const auto& entry : entries)
        for (size_t i = 0; i < chips_.size(); ++i)
            if (!stays[i] && chips_[i]->full == entry.text) {
                stays[i] = true;
                break;
            }
    for (size_t i = 0; i < chips_.size(); ++i) {
        auto& chip = *chips_[i];
        if (chip.to.isEmpty())
            continue;
        if (stays[i])
            before.push_back({chip.full, chip.button.getButtonText(), chip.at(moved()), chip.alphaAt(arrived())});
        else
            left_ = leave(chip.button) || left_;
    }
    dropChips();
    hidden_ = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        const int index = (int)i;
        auto chip = std::make_unique<Chip>([this, index] {
            if (onRemove)
                onRemove(index);
        });
        chip->button.setComponentID(look_.chipId);
        apply(*chip, entries[i]);
        chip->button.glyph = look_.glyph;
        chip->button.setClickingTogglesState(false);
        chip->button.setWantsKeyboardFocus(true);
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetLeftProperty, kHeight - 4);
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetRightProperty, kHeight - 4);
        chip->button.onClick = [this, index] {
            if (onOpen)
                onOpen(index);
        };
        chip->button.onTouchChanged = [this] { relight(); };
        chip->button.addKeyListener(&chip->keys);
        chip->close->setComponentID(look_.removeId);
        chip->close->setTitle(look_.removeTitle);
        chip->close->setTooltip(look_.removeTitle);
        chip->close->setWantsKeyboardFocus(true);
        chip->close->addKeyListener(&chip->keys);
        chip->close->onClick = [this, index] {
            if (onRemove)
                onRemove(index);
        };
        auto* raw = chip.get();
        chip->close->onStateChange = [this, raw] {
            raw->closeOver = raw->close->isOver();
            relight();
        };
        addAndMakeVisible(chip->button);
        chip->button.addAndMakeVisible(*chip->close); // a child of the chip: the x sits inside it
        const auto was =
            std::find_if(before.begin(), before.end(), [&](const Was& w) { return w.text == entries[i].text; });
        if (was != before.end()) {
            chip->from = chip->to = was->at;
            chip->fromAlpha = was->alpha;
            chip->button.setWords(was->label, was->at.getWidth());
            before.erase(was);
        }
        chips_.push_back(std::move(chip));
    }
    land(); // the carried chips stand where they were drawn until the flow moves them
    applyColours();
    resized();
    if (chips_.empty())
        fade_.setShown(false);
    else if (!wasShown)
        fade_.setShown(true);
    if (onLayoutChanged)
        onLayoutChanged();
}

juce::Button& ChatChipRow::chip(int index) { return chips_[(size_t)index]->button; }

juce::Button& ChatChipRow::removeButton(int index) { return *chips_[(size_t)index]->close; }

int ChatChipRow::slotHeight() const {
    if (!isVisible())
        return 0;
    return juce::jmax(1, juce::roundToInt(static_cast<float>(kHeight + kGap) * fade_.progress()));
}

int ChatChipRow::naturalWidth(const Chip& chip) const {
    return synth::ui::cardactions::fitWidth(chip.button, chip.full, kTextPad, 40) + 2 * kHeight - kTextPad;
}

// The words a chip that wide shows: whole, or cut from the ones that say most.
juce::String ChatChipRow::labelFor(Chip& chip, int width) const {
    const int room = synth::theme::AppLookAndFeel::textButtonLabelArea(chip.button, width).getWidth();
    const auto label = synth::ui::cardactions::fitText(chip.button, chip.full, room);
    return label != chip.full && chip.brief.isNotEmpty()
               ? synth::ui::cardactions::fitText(chip.button, chip.brief, room)
               : label;
}

std::vector<int> ChatChipRow::chipWidths() const {
    std::vector<int> widths;
    for (const auto& chip : chips_)
        widths.push_back(naturalWidth(*chip));
    return widths;
}

std::vector<bool> ChatChipRow::chipsAlwaysShown() const {
    std::vector<bool> always;
    for (const auto& chip : chips_)
        always.push_back(chip->always);
    return always;
}

ChatChipRow::Change ChatChipRow::setLayout(std::vector<juce::Rectangle<int>> chips, juce::Rectangle<int> more,
                                           int hidden) {
    Change change;
    bool changed = false;
    std::vector<juce::String> labels;
    for (size_t i = 0; i < chips_.size(); ++i) {
        const auto place = i < chips.size() ? chips[i] : juce::Rectangle<int>();
        labels.push_back(place.isEmpty() ? juce::String() : labelFor(*chips_[i], place.getWidth()));
        changed = changed || chips_[i]->to != place ||
                  (!place.isEmpty() && chips_[i]->button.getButtonText() != labels.back());
    }
    if (changed) {
        const float moveNow = moved(), arriveNow = arrived();
        const bool reduced = synth::ui::prefersReducedMotion();
        changeAnim_.stop(updater_);
        for (size_t i = 0; i < chips_.size(); ++i) {
            auto& chip = *chips_[i];
            const auto place = i < chips.size() ? chips[i] : juce::Rectangle<int>();
            const auto now = chip.at(moveNow);
            const bool wasDrawn = !chip.to.isEmpty();
            // Gliding to the other row would cross the chips there, and Reduce Motion glides nothing: fade over.
            const bool fadesOver =
                wasDrawn && (place.isEmpty() || place.getY() != chip.to.getY() || (reduced && place != now));
            if (fadesOver)
                change.leaves = leave(chip.button) || change.leaves;
            const bool arriving = !wasDrawn || fadesOver;
            chip.fromAlpha = arriving ? 0.0f : chip.alphaAt(arriveNow);
            chip.from = arriving ? place : now;
            chip.to = place;
            // After the picture above, which shows the old words.
            if (arriving)
                chip.button.setWords(labels[i], place.getWidth());
            else
                change.moves = chip.button.changeWords(labels[i], place.getWidth()) || change.moves;
            change.moves = change.moves || (!place.isEmpty() && chip.from != place);
            change.arrives = change.arrives || (!place.isEmpty() && chip.fromAlpha < 1.0f);
        }
        land();
        dirty_ = true;
    }
    if (!more.isEmpty() && more != morePlace_) {
        if (canMove() && (changed || moreFade_.isShown())) {
            if (moreFade_.isShown())
                change.leaves = leave(more_) || change.leaves;
            moreFade_.snapTo(false);
            moreWaits_ = true;
            change.arrives = true;
            dirty_ = true;
        }
        morePlace_ = more;
    }
    hidden_ = hidden;
    change.leaves = std::exchange(left_, false) || change.leaves;
    if (!dirty_)
        resized(); // a row that will play() is drawn there, at the start of its change
    return change;
}

// The row's own fade covers its first appearance; after that each change has to move by itself.
bool ChatChipRow::canMove() const {
    return fade_.progress() >= 1.0f && synth::ui::FadeVisibility::canAnimateIn(getParentComponent());
}

bool ChatChipRow::leave(juce::Component& source) {
    std::erase_if(leaving_, [](const auto& ghost) { return !ghost->isPlaying(); });
    auto ghost = std::make_unique<synth::ui::FadeOutPicture>();
    addChildComponent(*ghost);
    ghost->capture(source);
    if (!ghost->play())
        return false;
    leaving_.push_back(std::move(ghost));
    return true;
}

int ChatChipRow::leavingCount() const {
    int count = 0;
    for (const auto& ghost : leaving_)
        count += ghost->isPlaying() ? 1 : 0;
    return count;
}

float ChatChipRow::phase(double start, double length) const {
    if (change_ >= 1.0f)
        return 1.0f;
    const double now = static_cast<double>(change_) * (leadMs_ + moveMs_ + arriveMs_);
    if (length <= 0.0)
        return now >= start ? 1.0f : 0.0f;
    return synth::ui::easeOutCubic(static_cast<float>(juce::jlimit(0.0, 1.0, (now - start) / length)));
}

void ChatChipRow::land() {
    changeAnim_.stop(updater_);
    change_ = 1.0f;
    moreWaits_ = moreWaits_ && dirty_;
}

void ChatChipRow::play(const Change& all) {
    if (!std::exchange(dirty_, false))
        return;
    const double step =
        synth::ui::motionMs(synth::ui::FadeVisibility::kFadeInMs, synth::ui::FadeVisibility::kReducedMs);
    leadMs_ = all.leaves
                  ? synth::ui::motionMs(synth::ui::FadeVisibility::kFadeOutMs, synth::ui::FadeVisibility::kReducedMs)
                  : 0.0;
    moveMs_ = all.moves ? step : 0.0;
    arriveMs_ = all.arrives ? step : 0.0;
    const double total = leadMs_ + moveMs_ + arriveMs_;
    if (total <= 0.0 || !canMove()) {
        land();
        resized();
        return;
    }
    change_ = 0.0f;
    resized();
    changeAnim_.start(
        updater_, total, [](float t) { return t; },
        [this](float t) {
            change_ = t;
            resized();
        },
        [this] {
            change_ = 1.0f;
            moreWaits_ = false;
            resized();
        });
}

void ChatChipRow::stepChangeForTesting(float progress) {
    changeAnim_.stop(updater_);
    change_ = progress;
    resized();
}

int ChatChipRow::shownCount() const {
    int shown = 0;
    for (const auto& chip : chips_)
        shown += chip->button.isVisible() ? 1 : 0;
    return shown;
}

bool ChatChipRow::focusChip(int index) {
    if (index < 0 || index >= count() || !chips_[(size_t)index]->button.isVisible())
        return false;
    chips_[(size_t)index]->button.grabKeyboardFocus();
    return true;
}

juce::String ChatChipRow::texts() const {
    juce::StringArray all;
    for (const auto& chip : chips_)
        all.add(chip->full);
    return all.joinIntoString(" | ");
}

void ChatChipRow::hoverForTesting(int index, bool over) {
    if (index >= 0 && index < count())
        chips_[(size_t)index]->button.setOver(over);
}

void ChatChipRow::relight() {
    int now = -1;
    for (size_t i = 0; i < chips_.size(); ++i) {
        const bool touched = chips_[i]->touched();
        setChipRemoveLit(*chips_[i]->close, touched);
        if (touched && now < 0)
            now = (int)i;
    }
    if (now == lit_)
        return;
    lit_ = now;
    if (onLit)
        onLit(now);
}

void ChatChipRow::resized() {
    const float travel = synth::ui::prefersReducedMotion() ? 0.0f : static_cast<float>(ReplyQuoteStrip::kSlide);
    const int slide = juce::roundToInt(travel * (1.0f - fade_.progress()));
    for (auto& held : chips_) {
        auto& chip = *held;
        const bool drawn = !chip.to.isEmpty();
        chip.button.setVisible(drawn);
        chip.close->setVisible(drawn);
        if (!drawn)
            continue;
        const float alpha = chip.alphaAt(arrived());
        // Only the top row takes the arriving slide: on a lower one it would start over the row above.
        const int rise = slide + (chip.to.getY() == 0 ? juce::roundToInt(travel * (1.0f - alpha)) : 0);
        chip.button.setAlpha(alpha);
        chip.button.setBounds(chip.at(moved()).translated(0, -rise));
        chip.close->setBounds(chipRemoveBounds(chip.button.getLocalBounds()));
        chip.button.setWordsProgress(moved());
    }
    if (hidden_ > 0)
        more_.setText("+" + juce::String(hidden_), juce::dontSendNotification);
    more_.setBounds(morePlace_.translated(0, -slide));
    moreFade_.setShown(hidden_ > 0 && !(moreWaits_ && arrived() <= 0.0f));
}

void ChatChipRow::applyColours() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto& chip : chips_)
        synth::theme::applyChipStyle(chip->button, colours);
    more_.setColour(juce::Label::textColourId, colours.textMuted);
}

} // namespace synth
