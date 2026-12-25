#include "AIChatComponentSelection.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentWordReply.h"
#include "AIChatTitleBar.h"
#include "AddContextButton.h"
#include "ChatAtNames.h"
#include "ChatFieldDrop.h"
#include "ChatNameLinks.h"
#include "TestMode/TestModeStateProvider.h"
#include "UserSettings.h"
#include <algorithm>

namespace synth {

// Concern: the selection as context -- reading what is selected in the project while the panel shows, the chips that
// name it above the request field beside the pins, which kinds are hidden after a Send or an x, and the context a
// request carries apart from the words that route it.

namespace {
constexpr int kPollHz = 5; // a selection made elsewhere shows within a fifth of a second; nothing runs while hidden

// A dashed square, the marquee a selection is drawn with, at the chip's left end.
void paintSelectionGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
    juce::Path square;
    square.addRoundedRectangle(area.reduced(1.5f), 2.0f);
    juce::Path dashed;
    const float dashes[] = {2.5f, 1.5f};
    juce::PathStrokeType(1.2f).createDashedStroke(dashed, square, dashes, 2);
    g.setColour(colour);
    g.fillPath(dashed);
}

void replaceKind(std::vector<selectionctx::Part>& parts, const selectionctx::Part& part) {
    parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const auto& p) { return p.kind == part.kind; }),
                parts.end());
    parts.push_back(part);
}
// A pinned card goes by its own name: "Selected:" is the live selection's word.
juce::String pinText(const selectionctx::Part& part) {
    return part.kind == selectionctx::Kind::cards ? "Card: " + part.full : selectionctx::chipText(part);
}
} // namespace

AIChatComponent::SelectionChips::SelectionChips(AIChatComponent& owner)
    : chat(owner)
    , chipRow(std::make_unique<ChatChipRow>(ChatChipRow::Look{
          "aiSelectionChips", "Selection that goes with the message", "aiSelectionChip", "aiSelectionChipRemove",
          "aiSelectionChipsMore", "Remove this from the message", paintSelectionGlyph, /*riseFromBelow=*/true})) {
    chat.addChildComponent(*chipRow);
    chipRow->onLayoutChanged = [this] { chat.resized(); };
    chipRow->onRemove = [this](int index) { remove(index); };
    chipRow->onLit = [this](int index) { relight(index); };
    addContext = std::make_unique<AddContextButton>();
    chat.addAndMakeVisible(*addContext);
    installContextMenu();
    installFieldContext();
    synth::testmode::setStateProvider(*chipRow, [this](juce::DynamicObject& into) {
        into.setProperty("chips", (int)shown_.parts.size());
        into.setProperty("chipTexts", chipTexts());
        into.setProperty("live", selectionctx::sentLine(live_));
        into.setProperty("hidden", shown_.empty() && !live_.empty());
        into.setProperty("dismissed", (int)hidden_.size());
        into.setProperty("polling", isTimerRunning());
        into.setProperty("asks", asks_);
        into.setProperty("fieldHasKeys", chat.inputField.hasKeyboardFocus(true));
        into.setProperty("lastRequest", chat.wordReplies_->lastModelText());
        into.setProperty("points", pointTexts());
        into.setProperty("added", addedTexts());
        into.setProperty("pins", pinTexts());
    });
}

AIChatComponent::SelectionChips::~SelectionChips() { stopTimer(); }

void AIChatComponent::SelectionChips::refreshTooltips() {
    sync();
    addContext->refreshTooltip();
}

void AIChatComponent::askAboutSelection(const std::vector<selectionctx::Part>& pins) { selection_->askAbout(pins); }

void AIChatComponent::setSelectionProvider(std::function<selectionctx::Snapshot()> provider) {
    selection_->setProvider(std::move(provider));
}

void AIChatComponent::SelectionChips::setProvider(std::function<selectionctx::Snapshot()> provider) {
    provider_ = std::move(provider);
    syncTimer();
    poll();
}

void AIChatComponent::SelectionChips::syncTimer() {
    // Visible, not showing: the panel is shown with setVisible before its window is, and a hidden window shows no
    // panel anyway. A panel the user closed costs nothing.
    if (chat.isVisible() && provider_ != nullptr) {
        if (!isTimerRunning()) {
            startTimerHz(kPollHz);
            poll();
        }
    } else {
        stopTimer();
    }
}

void AIChatComponent::SelectionChips::poll() {
    auto now = provider_ != nullptr ? provider_() : selectionctx::Snapshot{};
    // A pin follows its thing (renamed, deleted, brought back by undo) while the selection stands still.
    if (now == live_ && pins.current() == pinsShown_)
        return;
    if (now != live_) {
        live_ = std::move(now);
        keyPin_.reset(); // a new selection: the key is about it, not about the control it named before
    }
    // A kind whose selection changed (or went) since it was sent or removed shows again, and so does an unpinned
    // thing once it has left the selection.
    hidden_.erase(std::remove_if(hidden_.begin(), hidden_.end(),
                                 [this](const auto& part) {
                                     return std::none_of(live_.parts.begin(), live_.parts.end(),
                                                         [&](const auto& now) { return now.isStill(part); });
                                 }),
                  hidden_.end());
    juce::StringArray selected;
    for (const auto& part : live_.parts) {
        selected.add(selectionctx::keyOf(part));
        for (const auto& item : part.items)
            selected.add(selectionctx::keyOf(item));
    }
    for (int i = dropped_.size(); --i >= 0;)
        if (!selected.contains(dropped_[i]))
            dropped_.remove(i);
    sync();
}

void AIChatComponent::SelectionChips::sync() {
    // Points, then pins, then the selection: a selected thing that gets pinned stays where its chip is.
    pinsShown_ = pins.current();
    shown_ = {};
    from_.clear();
    const auto show = [this](const selectionctx::Part& part, Source source) {
        shown_.parts.push_back(part);
        from_.push_back(source);
    };
    for (const auto& point : points_)
        show(point, Source::point);
    auto taken = dropped_;
    for (const auto& pin : pinsShown_) {
        show(pin, Source::pin);
        taken.add(selectionctx::keyOf(pin));
    }
    selectionctx::Snapshot visible;
    for (const auto& part : live_.parts)
        if (!isHidden(part))
            visible.parts.push_back(part);
    for (const auto& part : withoutKeys(visible, taken)) { // pinned and selected: the pinned chip alone
        // A control pinned by its words alone (no id) is the same control as the touched one of those words.
        const auto byName =
            part.kind == selectionctx::Kind::control ? selectionctx::pinnedPart(part.full) : std::nullopt;
        if (!byName || !taken.contains(selectionctx::keyOf(*byName)))
            show(part, Source::live);
    }
    // Same kinds with other names change the chips' words in place: a chip never blinks empty while the selection
    // moves, and one holding the keys keeps them.
    chipRow->setEntries(entries());
    // A lit pin whose chip left unlights: nothing else will say so.
    if (litPin_ && std::none_of(pinsShown_.begin(), pinsShown_.end(), [this](const auto& pin) {
            return selectionctx::keyOf(pin) == selectionctx::keyOf(*litPin_);
        }))
        relight(-1);
    chat.resized();
}

std::vector<ChatChipRow::Entry> AIChatComponent::SelectionChips::entries() const {
    using Kind = selectionctx::Kind;
    const auto key = chat.titleBar != nullptr ? chat.titleBar->askSelectionKeyText() : juce::String();
    const juce::String back = key.isNotEmpty() ? " (" + key + " takes it off or back)" : juce::String();
    const bool keep = keepsPins();
    std::vector<ChatChipRow::Entry> out;
    for (size_t i = 0; i < shown_.parts.size(); ++i) {
        const auto& part = shown_.parts[i];
        if (from_[i] == Source::point) {
            ChatChipRow::Entry entry{part.full,
                                     "Point " + juce::String(part.number) + ": " + part.full,
                                     selectionctx::fullText(part) +
                                         ". Goes with your next message; Backspace removes it. Hover to light it in "
                                         "the project",
                                     part.number,
                                     {},
                                     /*always=*/true};
            entry.key = "point:" + juce::String(part.number);
            out.push_back(std::move(entry));
            continue;
        }
        if (from_[i] == Source::pin) {
            const auto text = pinText(part);
            const auto about = selectionctx::isAdded(part.kind) ? selectionctx::fullText(part) : text;
            ChatChipRow::Entry entry{text, "Pinned: " + text,
                                     about + (keep ? ". Stays in the chat until you remove it; Backspace removes it"
                                                   : ". Goes with your next message; Backspace removes it"),
                                     0, selectionctx::chipShortText(part)};
            entry.key = selectionctx::keyOf(part);
            entry.style = ChatChipRow::Style::pinned;
            out.push_back(std::move(entry));
            continue;
        }
        const auto words = part.kind == Kind::bars     ? "bars " + part.full.upToFirstOccurrenceOf(" on ", false, false)
                           : part.kind == Kind::marker ? "marker " + part.full
                                                       : part.full;
        const auto text = "Selected: " + words;
        ChatChipRow::Entry entry{
            text, text, selectionctx::fullText(part) + ". Goes with your next message; Backspace removes it" + back, 0,
            selectionctx::chipShortText(part)};
        entry.key = "live:" + juce::String((int)part.kind);
        entry.pinKey = part.items.size() == 1 ? selectionctx::keyOf(part.items.front()) : selectionctx::keyOf(part);
        entry.style = ChatChipRow::Style::selected;
        out.push_back(std::move(entry));
    }
    return out;
}

// Taken off a pin, a thing that is still selected does not come back as a dashed chip in its place.
void AIChatComponent::SelectionChips::unpin(const selectionctx::Part& pin) {
    const auto key = selectionctx::keyOf(pin);
    pins.remove(key);
    dropped_.addIfNotAlreadyThere(key);
    keyAdded_.removeString(key);
    if (keyPin_ && selectionctx::keyOf(*keyPin_) == key)
        keyPin_.reset();
}

void AIChatComponent::SelectionChips::remove(int index) {
    if (index < 0 || index >= (int)shown_.parts.size())
        return;
    const bool hadKeys = chipRow->hasKeyboardFocus(true);
    const auto removed = shown_.parts[(size_t)index];
    const auto source = from_[(size_t)index];
    if (source == Source::point) {
        removePoint(removed.number);
        if (points.removed)
            points.removed(removed.number);
        if (hadKeys)
            focusAfterRemoval(ChipGroup::selection, index);
        return;
    }
    if (source == Source::pin)
        unpin(removed);
    else
        for (const auto& part : live_.parts) // the raw part: the chip may show only the unpinned rest of it
            if (part.kind == removed.kind)
                replaceKind(hidden_, part);
    sync();
    if (hadKeys)
        focusAfterRemoval(ChipGroup::selection, index);
}

void AIChatComponent::SelectionChips::askAbout(const std::vector<selectionctx::Part>& add) {
    ++asks_;
    hidden_.clear();
    dropped_.clear();
    bool full = false;
    for (const auto& part : add)
        full = pins.add(part) == ChatPins::Added::full || full;
    live_ = {}; // read afresh, so the chips show whatever is selected now
    poll();
    sync();
    focusField();
    if (full)
        sayFull();
}

void AIChatComponent::SelectionChips::focusField() {
    ++chat.inputFocusRequests_;
    chat.inputField.grabKeyboardFocus();
}

bool AIChatComponent::SelectionChips::liveWasShown() const {
    return (provider_ != nullptr ? provider_() : selectionctx::Snapshot{}) == live_;
}

bool AIChatComponent::SelectionChips::selectionOn() const {
    return !live_.empty() && dropped_.isEmpty() &&
           std::none_of(live_.parts.begin(), live_.parts.end(), [this](const auto& part) { return isHidden(part); });
}

bool AIChatComponent::SelectionChips::isHidden(const selectionctx::Part& part) const {
    return std::any_of(hidden_.begin(), hidden_.end(), [&](const auto& gone) { return gone.isStill(part); });
}

// Taking off leaves the keys where they are (the knob or canvas the user is on), unless their chip just left.
void AIChatComponent::SelectionChips::toggle(const std::optional<selectionctx::Part>& control, bool panelWasOpen) {
    const bool named = control && control->kind == selectionctx::Kind::pinned && control->full.isNotEmpty();
    const bool seen = panelWasOpen && liveWasShown(); // before the read below shows it
    if (!named)
        poll(); // drops the last named control if the selection has moved on since
    const auto part = named ? control : keyPin_;
    if (!part || !(named || seen)) {
        toggleSelection(seen);
        return;
    }
    poll();
    ++asks_;
    const auto key = selectionctx::keyOf(*part);
    const bool held = pins.has(key);
    const bool off = panelWasOpen && held && keyAdded_.contains(key); // the key takes off only what it added
    const bool hadKeys = chipRow->hasKeyboardFocus(true);
    if (off)
        unpin(*part);
    else if (!held) {
        const auto added = pins.add(*part);
        if (added == ChatPins::Added::yes) {
            dropped_.removeString(key);
            keyAdded_.addIfNotAlreadyThere(key);
        } else if (added == ChatPins::Added::full) {
            sayFull();
        }
    }
    keyPin_ = part; // taken off by the key, the next press brings it back (unpin forgot it)
    sync();
    if (!off || hadKeys)
        focusField();
}

void AIChatComponent::SelectionChips::toggleSelection(bool panelWasOpen) {
    if (!(panelWasOpen && liveWasShown() && selectionOn())) {
        askAbout();
        return;
    }
    ++asks_;
    const bool hadKeys = chipRow->hasKeyboardFocus(true);
    for (const auto& part : live_.parts)
        replaceKind(hidden_, part);
    sync();
    if (hadKeys)
        focusField();
}

void AIChatComponent::SelectionChips::projectReplaced() {
    chat.editVersions_->dropSnapshots();
    chat.editWatch_->dropSnapshots();
    clearPins();
}

void AIChatComponent::SelectionChips::forgetSent() {
    armed_ = {};
    current_ = {};
}

void AIChatComponent::SelectionChips::clearPins() {
    pins.clear();
    dropped_.clear();
    keyAdded_.clear();
    keyPin_.reset();
    sync();
}

void AIChatComponent::SelectionChips::clear() {
    hidden_.clear();
    points_.clear();
    litPoint_ = 0;
    if (points.cleared)
        points.cleared();
    armed_ = {};
    current_ = {};
    clearPins();
}

juce::StringArray AIChatComponent::SelectionChips::sentIds() const {
    juce::StringArray ids;
    for (const auto& part : current_.parts) {
        if (part.items.empty())
            ids.add(part.id);
        for (const auto& item : part.items)
            ids.add(item.id);
    }
    ids.removeEmptyStrings();
    return ids;
}

bool AIChatComponent::SelectionChips::keepsPins() const {
    auto* settings = chat.appProperties.getUserSettings();
    return settings == nullptr || settings->getBoolValue(synth::kKeepAddedContextSettingKey, true);
}

void AIChatComponent::SelectionChips::armChips() {
    poll();
    armed_ = shown_;
    for (const auto& part : live_.parts)
        replaceKind(hidden_, part); // the selection goes with this message; the pins stay, unless the setting says no
    if (!keepsPins())
        for (const auto& pin : pinsShown_)
            unpin(pin);
    const bool carriesPoints = !points_.empty();
    points_.clear(); // and so do the points: their outlines stay in the project, their chips leave
    sync();
    if (points.sent)
        points.sent(carriesPoints);
}

void AIChatComponent::SelectionChips::arm(const std::shared_ptr<const selectionctx::Snapshot>& sent) {
    armed_ = sent != nullptr ? pins.asOfNow(*sent) : selectionctx::Snapshot{};
}

void AIChatComponent::SelectionChips::beginRequest() {
    current_ = std::move(armed_);
    armed_ = {};
}

std::shared_ptr<const selectionctx::Snapshot> AIChatComponent::SelectionChips::snapshot() const {
    return current_.empty() ? nullptr : std::make_shared<const selectionctx::Snapshot>(current_);
}

void AIChatComponent::SelectionChips::stamp(AIChatComponent::MessageData& m) const { m.selection = snapshot(); }

int AIChatComponent::SelectionChips::nextPointNumber() const {
    for (int number = 1; number <= selectionctx::kMaxPoints; ++number)
        if (std::none_of(points_.begin(), points_.end(), [number](const auto& p) { return p.number == number; }))
            return number;
    return 0;
}

bool AIChatComponent::SelectionChips::addPoint(int number, const juce::String& full) {
    const auto part = selectionctx::pointPart(number, full);
    if (!part || std::any_of(points_.begin(), points_.end(), [number](const auto& p) { return p.number == number; }))
        return false;
    points_.push_back(*part);
    std::sort(points_.begin(), points_.end(), [](const auto& a, const auto& b) { return a.number < b.number; });
    sync();
    return true;
}

void AIChatComponent::SelectionChips::removePoint(int number) {
    points_.erase(
        std::remove_if(points_.begin(), points_.end(), [number](const auto& p) { return p.number == number; }),
        points_.end());
    if (litPoint_ == number)
        litPoint_ = 0;
    sync();
}

juce::String AIChatComponent::SelectionChips::pointTexts() const {
    juce::StringArray all;
    for (const auto& point : points_)
        all.add(juce::String(point.number) + ":" + point.full);
    return all.joinIntoString("|");
}

// The chip under the pointer or holding the keys lights its part in the project: a point's box, or what a pin names.
void AIChatComponent::SelectionChips::relight(int index) {
    const bool valid = index >= 0 && index < (int)shown_.parts.size();
    const int number = valid && from_[(size_t)index] == Source::point ? shown_.parts[(size_t)index].number : 0;
    if (number != litPoint_) {
        const int before = litPoint_;
        litPoint_ = number;
        if (points.lit) {
            if (before > 0)
                points.lit(before, false);
            if (number > 0)
                points.lit(number, true);
        }
    }
    const auto pin = valid && from_[(size_t)index] == Source::pin
                         ? std::optional<selectionctx::Part>(shown_.parts[(size_t)index])
                         : std::nullopt;
    if (pin == litPin_)
        return;
    const auto before = std::exchange(litPin_, pin);
    if (pins.hooks.light) {
        if (before)
            pins.hooks.light(*before, false);
        if (pin)
            pins.hooks.light(*pin, true);
    }
}

void AIChatComponent::SelectionChips::placeAddContext(juce::Rectangle<int>& row) {
    constexpr int kSendRowHeight = 40; // the row's resting height: the button sits centred on its bottom line
    constexpr int kGap = 4;
    auto slot = row.removeFromLeft(AddContextButton::kSize);
    row.removeFromLeft(kGap);
    addContext->setBounds(
        slot.removeFromBottom(kSendRowHeight).withSizeKeepingCentre(AddContextButton::kSize, AddContextButton::kSize));
}

void AIChatComponent::SelectionChips::focusAfterRemoval(ChipGroup group, int index) {
    // The line reads card quote, reply chips, selection chips; the keys go to the chip that took the removed one's
    // place, else the first chip of the next group, else the request field.
    auto& words = *chat.wordReplies_->chipRow;
    bool moved = false;
    if (group == ChipGroup::card)
        moved = words.focusChip(0) || chipRow->focusChip(0);
    else if (group == ChipGroup::words)
        moved = words.focusChip(index) || chipRow->focusChip(0);
    else
        moved = chipRow->focusChip(index);
    if (!moved) {
        ++chat.inputFocusRequests_;
        chat.inputField.grabKeyboardFocus();
    }
}

} // namespace synth

namespace synth {

// Concern: what the + menu puts with the next message -- its items and submenus, the presets, samples and the whole
// project that join the chips from it (docs/ai/chat-component.md#selection-as-context), and the earlier AI card a pick
// turns into the card quote.

namespace {
using Item = AddContextButton::Item;

constexpr size_t kMaxTrackAndClipItems = 30; // of each
constexpr size_t kMaxSoundItems = 12;
constexpr size_t kMaxCardItems = 12;

Item line(const juce::String& label, std::function<void()> run) { return {label, nullptr, std::move(run)}; }

Item emptyLine(const juce::String& why) { return {why, nullptr, nullptr, nullptr, false}; }

Item submenu(const juce::String& label, std::function<std::vector<Item>()> children) {
    return {label, nullptr, nullptr, std::move(children)};
}
} // namespace

bool AIChatComponent::SelectionChips::addPart(const std::optional<selectionctx::Part>& part) {
    if (!part)
        return false;
    const auto added = pins.add(*part);
    if (added == ChatPins::Added::no)
        return false;
    sync();
    focusField();
    if (added == ChatPins::Added::full)
        sayFull();
    return added == ChatPins::Added::yes;
}

void AIChatComponent::SelectionChips::sayFull() {
    const auto message = juce::String(ChatPins::kMax) + " things is the most a message can carry. Remove one first.";
    juce::AccessibilityHandler::postAnnouncement(message, juce::AccessibilityHandler::AnnouncementPriority::medium);
    if (pins.hooks.notify)
        pins.hooks.notify(message);
}

bool AIChatComponent::SelectionChips::addPreset(const juce::String& name, const juce::String& detail) {
    return addPart(selectionctx::presetPart(name, detail));
}

bool AIChatComponent::SelectionChips::addSample(const juce::String& name, const juce::String& detail) {
    return addPart(selectionctx::samplePart(name, detail));
}

bool AIChatComponent::SelectionChips::addWholeProject() { return addPart(selectionctx::projectPart()); }

void AIChatComponent::SelectionChips::addPin(const namelinks::PartRef& picked) {
    const auto pin = pins.hooks.forLink ? pins.hooks.forLink(picked.kind, picked.id.getLargeIntValue())
                                        : selectionctx::pinnedPart(picked.name);
    if (pin)
        askAbout({*pin});
}

juce::String AIChatComponent::SelectionChips::addedTexts() const {
    juce::StringArray all;
    for (const auto& part : pinsShown_)
        if (selectionctx::isAdded(part.kind))
            all.add(selectionctx::chipText(part));
    return all.joinIntoString("|");
}

juce::String AIChatComponent::SelectionChips::pinTexts() const {
    juce::StringArray all;
    for (const auto& part : pinsShown_)
        all.add(pinText(part));
    return all.joinIntoString("|");
}

bool AIChatComponent::SelectionChips::carriesProject() const {
    return std::any_of(current_.parts.begin(), current_.parts.end(),
                       [](const auto& part) { return part.kind == selectionctx::Kind::project; });
}

void AIChatComponent::SelectionChips::installContextMenu() {
    const auto trackAndClipItems = [this] {
        std::vector<Item> tracks, clips;
        const auto parts = namelinks::hooks().parts ? namelinks::hooks().parts() : std::vector<namelinks::PartRef>();
        for (const auto& part : parts) {
            if (part.kind != namelinks::PartKind::track && part.kind != namelinks::PartKind::clip)
                continue;
            auto& into = part.kind == namelinks::PartKind::track ? tracks : clips;
            if (into.size() < kMaxTrackAndClipItems)
                into.push_back(line(part.name, [this, part] { addPin(part); }));
        }
        if (tracks.empty() && clips.empty())
            return std::vector<Item>{emptyLine("No tracks or clips yet")};
        if (!tracks.empty() && !clips.empty())
            tracks.push_back({{}, nullptr, nullptr, nullptr, true, true});
        tracks.insert(tracks.end(), clips.begin(), clips.end());
        return tracks;
    };
    const auto presetItems = [this] {
        const auto all = sources.presets ? sources.presets() : std::vector<PresetChoice>();
        if (all.empty())
            return std::vector<Item>{emptyLine("No presets")};
        std::vector<Item> out;
        juce::StringArray categories;
        for (const auto& preset : all)
            categories.addIfNotAlreadyThere(preset.category);
        for (const auto& category : categories)
            out.push_back(submenu(category.isEmpty() ? "Other" : category, [this, all, category] {
                std::vector<Item> inside;
                for (const auto& preset : all)
                    if (preset.category == category)
                        inside.push_back(line(preset.name, [this, preset] { addPreset(preset.name, preset.detail); }));
                return inside;
            }));
        return out;
    };
    const auto soundItems = [this] {
        const auto all = sources.favouriteSounds ? sources.favouriteSounds() : std::vector<SoundChoice>();
        std::vector<Item> out;
        for (const auto& sound : all) {
            if (out.size() >= kMaxSoundItems)
                break;
            out.push_back(line(sound.name, [this, sound] { addSample(sound.name, sound.detail); }));
        }
        if (out.empty())
            out.push_back(emptyLine("No favourite sounds yet"));
        out.push_back({{}, nullptr, nullptr, nullptr, true, true});
        auto browse = line("Browse sounds...", [this] {
            if (sources.openSoundBrowser)
                sources.openSoundBrowser();
        });
        browse.enabled = sources.openSoundBrowser != nullptr;
        out.push_back(std::move(browse));
        return out;
    };
    const auto cardItems = [this] {
        std::vector<Item> out;
        for (auto i = (int)chat.messages.size() - 1; i >= 0 && out.size() < kMaxCardItems; --i) {
            const auto& m = chat.messages[(size_t)i];
            if (CardReply::isTarget(m))
                out.push_back(line(CardReply::titleOf(m), [this, id = m.id] { chat.cardReply_->begin(id); }));
        }
        if (out.empty())
            out.push_back(emptyLine("No AI cards in this chat yet"));
        return out;
    };
    addContext->setItems(
        {{"Selection",
          [this] { return chat.titleBar != nullptr ? chat.titleBar->askSelectionKeyText() : juce::String(); },
          [this] { toggleSelection(true); },
          {},
          true,
          false,
          [this] {
              poll(); // the tick and the pick are about what is selected now
              return live_.empty() ? juce::String("nothing selected") : juce::String();
          },
          [this] { return selectionOn(); }},
         {"Point at something",
          [this] { return chat.titleBar != nullptr ? chat.titleBar->pointKeyText() : juce::String(); },
          [this] {
              if (points.requested)
                  points.requested();
          }},
         submenu("Track or clip", trackAndClipItems),
         submenu("Preset", presetItems),
         submenu("Sound or sample", soundItems),
         submenu("Earlier AI card", cardItems),
         line("Whole project", [this] { addWholeProject(); })});
}

} // namespace synth

namespace synth {

// Concern: what the request field itself takes -- the frame that holds it and the + button (drops of audio files,
// browser sounds and earlier AI cards) and the @ list (docs/ai/chat-component.md#selection-as-context).

namespace {
constexpr int kMaxSoundMatches = 5;

// Prefix matches first, each group in the order the sources gave (cards, tracks, clips, presets, sounds).
std::vector<ChatAtNames::Choice> ranked(const juce::String& query, std::vector<ChatAtNames::Choice> all) {
    all.erase(std::remove_if(all.begin(), all.end(), [&](const auto& c) { return !c.name.containsIgnoreCase(query); }),
              all.end());
    std::stable_partition(all.begin(), all.end(), [&](const auto& c) { return c.name.startsWithIgnoreCase(query); });
    return all;
}
} // namespace

void AIChatComponent::SelectionChips::installFieldContext() {
    outline = std::make_unique<ChatDropOutline>();
    chat.addChildComponent(*outline);
    drop = std::make_unique<ChatFieldDrop>(chat);
    drop->hooks.fieldArea = [this] { return addContext->getBounds().getUnion(chat.inputField.getBounds()); };
    drop->hooks.over = [this](bool over) { outline->setOver(over); };
    drop->hooks.takesCard = [this](std::int64_t id) {
        const int index = chat.cardReply_->indexOf(id);
        return index >= 0 && CardReply::isTarget(chat.messages[(size_t)index]);
    };
    drop->hooks.cardDropped = [this](std::int64_t id) { chat.cardReply_->begin(id); };
    drop->hooks.filesDropped = [this](const juce::StringArray& paths) {
        for (const auto& path : paths) {
            const auto known = sources.soundAt ? sources.soundAt(path) : std::nullopt;
            addSample(juce::File(path).getFileName(), known ? known->detail : juce::String());
        }
    };
    synth::testmode::setStateProvider(*outline, [this](juce::DynamicObject& into) {
        into.setProperty("dropHighlight", outline->isOver());
        into.setProperty("lastDrop", drop->lastDrop());
    });

    atNames = std::make_unique<ChatAtNames>(chat.inputField);
    chat.addChildComponent(*atNames);
    atNames->find = [this](const juce::String& query) {
        std::vector<ChatAtNames::Choice> all;
        const auto parts = namelinks::hooks().parts ? namelinks::hooks().parts() : std::vector<namelinks::PartRef>();
        for (const auto kind : {namelinks::PartKind::card, namelinks::PartKind::track, namelinks::PartKind::clip})
            for (const auto& part : parts)
                if (part.kind == kind)
                    all.push_back({part.name,
                                   kind == namelinks::PartKind::card    ? "card"
                                   : kind == namelinks::PartKind::track ? "track"
                                                                        : "clip",
                                   {},
                                   part.id});
        for (const auto& preset : sources.presets ? sources.presets() : std::vector<PresetChoice>())
            all.push_back({preset.name, "preset", preset.detail});
        if (sources.searchSounds)
            for (const auto& sound : sources.searchSounds(query, kMaxSoundMatches))
                all.push_back({sound.name, "sample", sound.detail});
        return ranked(query, std::move(all));
    };
    atNames->picked = [this](const ChatAtNames::Choice& choice) {
        if (choice.kind == "preset")
            addPreset(choice.name, choice.detail);
        else if (choice.kind == "sample")
            addSample(choice.name, choice.detail);
        else
            addPin({choice.kind == "card"    ? namelinks::PartKind::card
                    : choice.kind == "track" ? namelinks::PartKind::track
                                             : namelinks::PartKind::clip,
                    choice.id, choice.name});
    };
}

// The panel is the drop target the window finds; everything is the helper's.
bool AIChatComponent::isInterestedInFileDrag(const juce::StringArray& f) {
    return selection_->drop->isInterestedInFileDrag(f);
}
void AIChatComponent::fileDragEnter(const juce::StringArray& f, int x, int y) {
    selection_->drop->fileDragEnter(f, x, y);
}
void AIChatComponent::fileDragExit(const juce::StringArray& f) { selection_->drop->fileDragExit(f); }
void AIChatComponent::filesDropped(const juce::StringArray& f, int x, int y) {
    selection_->drop->filesDropped(f, x, y);
}
bool AIChatComponent::isInterestedInDragSource(const SourceDetails& d) {
    return selection_->drop->isInterestedInDragSource(d);
}
void AIChatComponent::itemDragEnter(const SourceDetails& d) { selection_->drop->itemDragEnter(d); }
void AIChatComponent::itemDragMove(const SourceDetails& d) { selection_->drop->itemDragMove(d); }
void AIChatComponent::itemDragExit(const SourceDetails& d) { selection_->drop->itemDragExit(d); }
void AIChatComponent::itemDropped(const SourceDetails& d) { selection_->drop->itemDropped(d); }

bool AIChatComponent::SelectionChips::dragOverField(std::optional<juce::Point<int>> screen) {
    const bool over =
        screen && chat.isVisible() && drop->hooks.fieldArea().contains(chat.getLocalPoint(nullptr, *screen));
    outline->setOver(over);
    return over;
}

void AIChatComponent::SelectionChips::placeInputRow(juce::Rectangle<int> row) {
    placeAddContext(row);
    chat.inputField.setBounds(row);
    outline->setBounds(chat.inputField.getBounds());
}

} // namespace synth
