#include "ChatChipRow.h"
#include "CardActionRow.h"
#include "ChipWordsButton.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeOutPicture.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Theme/ReadableText.h"
#include "WordReplyButtons.h"

namespace synth {

// Concern: the chips' look, their keys and their motion. The chat decides which chips exist and where each goes.

namespace {
constexpr int kTextPad = 8;
constexpr float kGlyphSize = 12.0f;
constexpr float kBadgeSize = 14.0f;
constexpr float kPinFill = 0.2f;  // the accent over a pinned chip's fill
constexpr int kChevronWidth = 14; // the chevron of a chip that opens a list, left of its x

// A pinned chip's border: the accent, nudged off the page like the chip's own.
juce::Colour pinnedBorder(const synth::theme::Colors& colours) {
    return synth::theme::nudgeToContrast(colours.accent, {colours.bg0}, 3.0);
}
} // namespace

/** A chip that says when the pointer or the keys are on it, and draws its row's glyph. */
class ChatChipRow::ChipButton : public ChipWordsButton {
public:
    std::function<void()> onTouchChanged;
    std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> glyph;
    int badge = 0;
    Style style = Style::plain;
    std::function<void(juce::Graphics&, juce::Rectangle<float>, const synth::theme::Colors&)> mark;
    /** 0 without the chevron, 1 with it: between while a chip gains or loses its list. */
    synth::ui::FadeAmount chevron{*this};
    bool opens = false; // Entry::opens
    /** 0 selected (dashed), 1 pinned (filled): between while one turns into the other. */
    synth::ui::FadeAmount pin{*this};
    bool touched() const { return over_ || hasKeyboardFocus(false); }
    void setOver(bool over) {
        over_ = over;
        if (onTouchChanged)
            onTouchChanged();
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        ChipWordsButton::paintButton(g, highlighted, down);
        const juce::Rectangle<float> box(6.0f, (static_cast<float>(getHeight()) - kGlyphSize) * 0.5f, kGlyphSize,
                                         kGlyphSize);
        if (badge > 0)
            paintBadge(g);
        else if (style != Style::plain)
            paintPinState(g, box);
        else if (glyph)
            glyph(g, box, synth::theme::themeOf(*this).colors.textPrimary);
        if (chevron.value() > 0.0f)
            paintChevron(g);
    }

private:
    void paintChevron(juce::Graphics& g) const {
        const float x = static_cast<float>(getWidth() - (kHeight - 4) - kChevronWidth);
        const float y = static_cast<float>(getHeight()) * 0.5f;
        juce::Path up;
        up.startNewSubPath(x + 4.0f, y + 1.5f);
        up.lineTo(x + 7.0f, y - 1.5f);
        up.lineTo(x + 10.0f, y + 1.5f);
        g.setColour(synth::theme::themeOf(*this).colors.textMuted.withMultipliedAlpha(chevron.value()));
        g.strokePath(up, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // The border and glyph of the two chat-context looks, cross-faded by `pin`.
    void paintPinState(juce::Graphics& g, juce::Rectangle<float> box) const {
        const auto& theme = synth::theme::themeOf(*this);
        const float pinned = pin.value();
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (pinned < 1.0f) {
            juce::Path outline, dashed;
            outline.addRoundedRectangle(bounds, theme.metrics.pillRadius);
            const float dashes[] = {4.0f, 3.0f};
            juce::PathStrokeType(theme.metrics.borderWidth).createDashedStroke(dashed, outline, dashes, 2);
            g.setColour(synth::theme::nudgeToContrast(theme.colors.border, {theme.colors.bg0}, 3.0)
                            .withMultipliedAlpha(1.0f - pinned));
            g.fillPath(dashed);
            if (glyph)
                glyph(g, box, theme.colors.textPrimary.withMultipliedAlpha(1.0f - pinned));
        }
        if (pinned > 0.0f) {
            g.setColour(pinnedBorder(theme.colors).withMultipliedAlpha(pinned));
            g.drawRoundedRectangle(bounds, theme.metrics.pillRadius, theme.metrics.borderWidth);
            if (mark) {
                juce::Graphics::ScopedSaveState state(g);
                g.beginTransparencyLayer(pinned);
                mark(g, box, theme.colors);
                g.endTransparencyLayer();
            } else {
                synth::theme::paintGlyph(g, synth::theme::Glyph::PinOn, box,
                                         theme.colors.accent.withMultipliedAlpha(pinned));
            }
        }
    }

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

/** "+n": a box the keys reach where the row can open a list, else a quiet count. */
class ChatChipRow::MoreButton : public juce::Button {
public:
    MoreButton()
        : juce::Button({}) {}
    bool pressable = false;
    juce::KeyListener* steps = nullptr;
    void paintButton(juce::Graphics& g, bool highlighted, bool) override {
        const auto& theme = synth::theme::themeOf(*this);
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (pressable) {
            g.setColour(theme.colors.surfaceHi.brighter(highlighted ? 0.1f : 0.0f));
            g.fillRoundedRectangle(bounds, theme.metrics.pillRadius);
            g.setColour(synth::theme::nudgeToContrast(theme.colors.border, {theme.colors.bg0}, 3.0));
            g.drawRoundedRectangle(bounds, theme.metrics.pillRadius, theme.metrics.borderWidth);
            synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this, theme.metrics.pillRadius);
        }
        g.setColour(pressable ? theme.colors.textPrimary : theme.colors.textMuted);
        g.setFont(juce::Font(juce::FontOptions(13.0f)));
        g.drawText(getButtonText(), getLocalBounds(),
                   pressable ? juce::Justification::centred : juce::Justification::centredLeft, false);
    }
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
};

struct ChatChipRow::Chip {
    // Left and Right walk the row's drawn chips; at either end the key is kept, so the app never moves for it.
    struct StepKeys final : juce::KeyListener {
        std::function<void(int)> step;
        bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
            const bool left = key == juce::KeyPress::leftKey;
            if (!left && key != juce::KeyPress::rightKey)
                return false;
            step(left ? -1 : 1);
            return true;
        }
    };
    explicit Chip(std::function<void()> remove)
        : keys(std::move(remove)) {}
    ChipButton button;
    juce::String key;           // Entry::key
    juce::StringArray itemKeys; // Entry::itemKeys
    int items = 1;              // Entry::items
    bool early = false;         // Entry::early
    juce::String full;          // the whole words; the button shows them cut to fit
    juce::String brief;         // the words without their type prefix, shown instead of `full` when it has to be cut
    bool always = false;        // Entry::always
    std::unique_ptr<juce::Button> close = makeWordReplyButton(WordReplyButtonKind::Remove);
    ChipRemoveKeys keys;
    StepKeys steps;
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
    : look_(std::move(look))
    , more_(std::make_unique<MoreButton>())
    , moreFade_(std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{more_.get()})) {
    setComponentID(look_.rowId);
    setTitle(look_.rowTitle);
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setInterceptsMouseClicks(false, true);
    more_->setComponentID(look_.moreId);
    more_->setInterceptsMouseClicks(false, false);
    more_->setWantsKeyboardFocus(false);
    more_->onClick = [this] {
        if (onMore)
            onMore();
    };
    addChildComponent(*more_);
    moreFade_->snapTo(false);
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
    if (more_->steps != nullptr) {
        more_->removeKeyListener(more_->steps);
        delete more_->steps;
    }
}

// What Left and Right walk, in the order drawn: the chips that give way first, "+n", then the rest.
std::vector<juce::Component*> ChatChipRow::walk() const {
    std::vector<juce::Component*> out;
    bool moreAdded = !(more_->pressable && hidden_ > 0);
    for (const auto& chip : chips_) {
        if (!moreAdded && !chip->early) {
            out.push_back(more_.get());
            moreAdded = true;
        }
        if (!chip->to.isEmpty())
            out.push_back(&chip->button);
    }
    if (!moreAdded)
        out.push_back(more_.get());
    return out;
}

void ChatChipRow::step(const juce::Component& from, int by) {
    const auto all = walk();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i] == &from || all[i]->isParentOf(&from)) {
            const int next = (int)i + by;
            if (juce::isPositiveAndBelow(next, (int)all.size()))
                all[(size_t)next]->grabKeyboardFocus();
            return;
        }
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

bool ChatChipRow::sameChip(const Chip& chip, const Entry& entry) {
    if (entry.key.isEmpty())
        return chip.full == entry.text;
    if (chip.button.style == Style::selected && entry.style == Style::pinned)
        return !chip.itemKeys.isEmpty() && std::all_of(chip.itemKeys.begin(), chip.itemKeys.end(),
                                                       [&](const auto& key) { return entry.itemKeys.contains(key); });
    return chip.key == entry.key;
}

void ChatChipRow::apply(Chip& chip, const Entry& entry) {
    const bool restyled = chip.button.style != entry.style;
    chip.key = entry.key;
    chip.itemKeys = entry.itemKeys;
    chip.items = entry.items;
    chip.early = entry.early;
    chip.button.style = entry.style;
    chip.button.mark = entry.mark;
    chip.button.opens = entry.opens;
    chip.button.chevron.setShown(entry.opens);
    chip.button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetRightProperty,
                                    kHeight - 4 + (entry.opens ? kChevronWidth : 0));
    if (chip.button.getParentComponent() != nullptr) // not yet: a new chip fills once it is on the row
        chip.button.pin.setShown(entry.style == Style::pinned);
    if (restyled)
        applyColours(chip);
    chip.full = entry.text;
    chip.brief = entry.shortText;
    chip.button.setTitle(entry.title);
    chip.button.setTooltip(entry.tooltip);
    chip.button.badge = entry.badge;
    chip.always = entry.always;
    if (!chip.button.pin.isFading())
        applyColours(chip);
    chip.button.repaint();
}

void ChatChipRow::setEntries(const std::vector<Entry>& entries) {
    const bool wasShown = isShown();
    // A pinned chip is one thing: in place only when it is still that one, or the selected one it came from. Two
    // selected chips swap words in place (the selection moved).
    bool inPlace = entries.size() == chips_.size() && !chips_.empty();
    for (size_t i = 0; inPlace && i < entries.size(); ++i) {
        const auto was = chips_[i]->button.style;
        inPlace = was == Style::pinned || entries[i].style == Style::pinned ? sameChip(*chips_[i], entries[i])
                                                                            : was == entries[i].style;
    }
    if (inPlace) {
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
        size_t entry;
        juce::String label;
        juce::Rectangle<int> at;
        float alpha;
        bool pinned, opens;
    };
    std::vector<Was> before;
    std::vector<bool> stays(chips_.size(), false);
    for (size_t e = 0; e < entries.size(); ++e)
        for (size_t i = 0; i < chips_.size(); ++i)
            if (!stays[i] && sameChip(*chips_[i], entries[e])) {
                stays[i] = true;
                auto& chip = *chips_[i];
                if (!chip.to.isEmpty())
                    before.push_back({e, chip.button.getButtonText(), chip.at(moved()), chip.alphaAt(arrived()),
                                      chip.button.style == Style::pinned, chip.button.opens});
                break;
            }
    for (size_t i = 0; i < chips_.size(); ++i)
        if (!stays[i] && !chips_[i]->to.isEmpty())
            left_ = leave(chips_[i]->button) || left_;
    dropChips();
    hidden_ = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        const int index = (int)i;
        auto chip = std::make_unique<Chip>([this, index] {
            if (onRemove)
                onRemove(index);
        });
        chip->button.setComponentID(look_.chipId);
        const auto was = std::find_if(before.begin(), before.end(), [i](const Was& w) { return w.entry == i; });
        // A new chip wears its look at once; a carried one starts in the look it had, so apply() fills it.
        chip->button.style = entries[i].style;
        chip->button.pin.snapTo(was != before.end() ? was->pinned : entries[i].style == Style::pinned);
        chip->button.opens = entries[i].opens;
        chip->button.chevron.snapTo(was != before.end() ? was->opens : entries[i].opens);
        apply(*chip, entries[i]);
        chip->button.glyph = look_.glyph;
        chip->button.setClickingTogglesState(false);
        chip->button.setWantsKeyboardFocus(true);
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetLeftProperty, kHeight - 4);
        chip->button.onClick = [this, index] {
            if (onOpen && chips_[(size_t)index]->button.opens)
                onOpen(index);
        };
        chip->button.onTouchChanged = [this] { relight(); };
        chip->button.addKeyListener(&chip->keys);
        chip->close->setComponentID(look_.removeId);
        chip->close->setTitle(look_.removeTitle);
        chip->close->setTooltip(look_.removeTitle);
        chip->close->setWantsKeyboardFocus(true);
        chip->close->addKeyListener(&chip->keys);
        chip->steps.step = [this, index](int by) { step(chips_[(size_t)index]->button, by); };
        chip->button.addKeyListener(&chip->steps);
        chip->close->addKeyListener(&chip->steps);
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
        chip->button.addAndMakeVisible(*chip->close);                 // a child of the chip: the x sits inside it
        chip->button.pin.setShown(entries[i].style == Style::pinned); // a selected chip that was pinned fills
        if (was != before.end()) {
            chip->from = chip->to = was->at;
            chip->fromAlpha = was->alpha;
            chip->button.setWords(was->label, was->at.getWidth());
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

juce::Button& ChatChipRow::moreButton() { return *more_; }

int ChatChipRow::slotHeight() const {
    if (!isVisible())
        return 0;
    return juce::jmax(1, juce::roundToInt(static_cast<float>(kHeight + kGap) * fade_.progress()));
}

int ChatChipRow::naturalWidth(const Chip& chip, const juce::String& words) const {
    return synth::ui::cardactions::fitWidth(chip.button, words, kTextPad, 40) + 2 * kHeight - kTextPad +
           (chip.button.opens ? kChevronWidth : 0);
}

// The words a chip that wide shows: whole, or cut from the ones that say most.
juce::String ChatChipRow::labelFor(Chip& chip, int width) const {
    const int room = synth::theme::AppLookAndFeel::textButtonLabelArea(chip.button, width).getWidth();
    const auto label = synth::ui::cardactions::fitText(chip.button, chip.full, room);
    return label != chip.full && chip.brief.isNotEmpty()
               ? synth::ui::cardactions::fitText(chip.button, chip.brief, room)
               : label;
}

// A group whose names cannot fit a row shows its count, so it asks for the count's width, not a whole row.
std::vector<int> ChatChipRow::chipWidths(int rowWidth) const {
    std::vector<int> widths;
    for (const auto& chip : chips_) {
        int width = naturalWidth(*chip, chip->full);
        if (width > rowWidth && chip->button.opens && chip->brief.isNotEmpty())
            width = naturalWidth(*chip, chip->brief);
        widths.push_back(width);
    }
    return widths;
}

std::vector<bool> ChatChipRow::chipsAlwaysShown() const {
    std::vector<bool> always;
    for (const auto& chip : chips_)
        always.push_back(chip->always);
    return always;
}

std::vector<bool> ChatChipRow::chipsEarly() const {
    std::vector<bool> early;
    for (const auto& chip : chips_)
        early.push_back(chip->early);
    return early;
}

int ChatChipRow::leadingEarly() const {
    int count = 0;
    while (count < (int)chips_.size() && chips_[(size_t)count]->early)
        ++count;
    return count;
}

int ChatChipRow::itemsOf(int index) const { return chips_[(size_t)index]->items; }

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
        if (canMove() && (changed || moreFade_->isShown())) {
            if (moreFade_->isShown())
                change.leaves = leave(*more_) || change.leaves;
            moreFade_->snapTo(false);
            moreWaits_ = true;
            change.arrives = true;
            dirty_ = true;
        }
        morePlace_ = more;
    } else if (hidden > 0 && hidden != hidden_ && canMove() && moreFade_->isShown()) {
        change.leaves = leave(*more_) || change.leaves; // the count changes: the old one fades out under the new
        moreFade_->snapTo(false);
        moreWaits_ = true;
        change.arrives = true;
        dirty_ = true;
    }
    hidden_ = hidden;
    more_->pressable = onMore != nullptr;
    more_->setInterceptsMouseClicks(more_->pressable, false);
    more_->setWantsKeyboardFocus(more_->pressable && hidden > 0);
    const auto title = juce::String(hidden) + " more added, open the list";
    more_->setTitle(title);
    more_->setTooltip(more_->pressable ? title : juce::String());
    if (more_->pressable && more_->steps == nullptr) {
        auto* keys = new Chip::StepKeys();
        keys->step = [this](int by) { step(*more_, by); };
        more_->steps = keys;
        more_->addKeyListener(keys);
    }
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
    if (index < 0)
        return false;
    const auto all = walk();
    // The first thing drawn at or past chip `index`; "+n" counts as standing where the first hidden early chip was.
    for (auto* target : all) {
        int at = count();
        for (int i = 0; i < count(); ++i)
            if (&chips_[(size_t)i]->button == target)
                at = i;
        if (target == more_.get())
            for (int i = count(); --i >= 0;)
                if (chips_[(size_t)i]->early && chips_[(size_t)i]->to.isEmpty())
                    at = i;
        if (at >= index && at < count() && target->isVisible()) {
            target->grabKeyboardFocus();
            return true;
        }
    }
    return false;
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
    const float distance = synth::ui::prefersReducedMotion() ? 0.0f : static_cast<float>(ReplyQuoteStrip::kSlide);
    const float travel = look_.riseFromBelow ? -distance : distance;
    // The arriving slide goes to the row it cannot start over another from: the top one, or the bottom one rising.
    int slidingRow = 0;
    if (look_.riseFromBelow)
        for (const auto& chip : chips_)
            slidingRow = juce::jmax(slidingRow, chip->to.getY());
    const int slide = juce::roundToInt(travel * (1.0f - fade_.progress()));
    for (auto& held : chips_) {
        auto& chip = *held;
        const bool drawn = !chip.to.isEmpty();
        chip.button.setVisible(drawn);
        chip.close->setVisible(drawn);
        if (!drawn)
            continue;
        const float alpha = chip.alphaAt(arrived());
        const int rise = slide + (chip.to.getY() == slidingRow ? juce::roundToInt(travel * (1.0f - alpha)) : 0);
        chip.button.setAlpha(alpha);
        chip.button.setBounds(chip.at(moved()).translated(0, -rise));
        chip.close->setBounds(chipRemoveBounds(chip.button.getLocalBounds()));
        chip.button.setWordsProgress(moved());
    }
    if (hidden_ > 0)
        more_->setButtonText("+" + juce::String(hidden_));
    more_->setBounds(morePlace_.translated(0, -slide));
    more_->repaint();
    moreFade_->setShown(hidden_ > 0 && !(moreWaits_ && arrived() <= 0.0f));
}

// A pinned or selected chip draws its own border (paintPinState), and its fill takes the accent as it is pinned.
void ChatChipRow::applyColours(Chip& chip) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    synth::theme::applyChipStyle(chip.button, colours);
    if (chip.button.style == Style::plain)
        return;
    chip.button.setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    auto* button = &chip.button;
    const auto tint = [button, base = colours.surfaceHi, accent = colours.accent] {
        button->setColour(juce::TextButton::buttonColourId,
                          base.overlaidWith(accent.withAlpha(kPinFill * button->pin.value())));
    };
    button->pin.onFrame = tint;
    tint();
}

void ChatChipRow::applyColours() {
    for (auto& chip : chips_)
        applyColours(*chip);
    more_->repaint();
}

} // namespace synth
