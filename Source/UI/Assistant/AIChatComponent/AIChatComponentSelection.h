#pragma once

#include "AIChatComponent.h"
#include "ChatChipGroups.h"
#include "ChatChipRow.h"
#include "ChatPins.h"
#include "SelectionContext.h"
#include <functional>
#include <memory>

namespace synth {

class ChatChipList;
class AddContextButton;
class ChatDropOutline;
class ChatFieldDrop;
class ChatAtNames;

/** The groups of chips on the line above the request field, in the order they sit and Tab reaches them. */
enum class ChipGroup { card, words, selection };

/**
 * What is selected in the project, as chips above the request field (docs/ai/chat-component.md#selection-as-context):
 * one chip per kind (cards, clips, bars, tracks, notes, automation points, sections, the marker or control touched
 * last) on the line the card quote and the word-reply chips share. The
 * chips follow the live selection while the panel shows; after a Send or an x a kind stays hidden until its selection
 * changes. What the user added by name is a pin (ChatPins.h): it stays through sends until its x or a new chat.
 * Routing never reads any of it: the block (SelectionContext.h) joins the text only where it goes to the model. The
 * points the user drew a box for (Point, docs/ai/chat-component.md#point) are chips of the same row, numbered 1 to 9;
 * the app owns what each box covers and its outline, and hears of a chip's x, its hover and the send through `points`.
 */
struct AIChatComponent::SelectionChips : private juce::Timer {
    explicit SelectionChips(AIChatComponent& owner);
    ~SelectionChips() override;

    /** Where the selection is read from (the app); unset, nothing is selected. */
    void setProvider(std::function<selectionctx::Snapshot()> provider);
    /** Reads the selection now and shows what changed; the panel's 5 Hz timer calls it while the panel is visible. */
    void poll();
    /** Starts or stops reading with the panel's visibility. */
    void syncTimer();
    bool isPolling() const { return isTimerRunning(); }

    /** The parts the chips show now: the live selection minus what was sent or removed. */
    const selectionctx::Snapshot& shown() const { return shown_; }
    /** The live selection as last read. */
    const selectionctx::Snapshot& live() const { return live_; }
    /** A chip's x: unpins every thing of a group, or hides a live kind until its selection changes. */
    void remove(int index);
    /** Opens the list of everything added, on chip `index`'s first thing; -1 for "+n" (its first hidden thing). A
     *  second call while it is open closes it. */
    void openList(int index);
    /** The open list, null when none is. */
    ChatChipList* list() const;
    /** The ask-about-selection key or menu item: every kind shows again and the keys go to the request field;
     *  `add` is pinned. */
    void askAbout(const std::vector<selectionctx::Part>& add = {});
    int askCount() const noexcept { return asks_; }
    /** The ask-about-selection key: adds what it names to the message, or takes it off when it is already there.
     *  `control` is the control that had the keys (Kind::pinned); with none, the control the key named last, else the
     *  selection. `panelWasOpen` false (the key had to open the panel) always adds. */
    void toggle(const std::optional<selectionctx::Part>& control, bool panelWasOpen);
    /** The selection half of toggle(), which the + menu's Selection item shares. */
    void toggleSelection(bool panelWasOpen);
    /** True when something is selected and every part of it is a chip. */
    bool selectionOn() const;
    /** The keys were rebound: the chips' tooltips name the new key. */
    void refreshTooltips();
    /** A new or restored chat: nothing hidden, nothing armed or in flight. */
    void clear();

    /** Takes the shown parts for the message about to go; they hide until the selection changes. */
    void armChips();
    /** Puts back what an earlier message carried (Try again, Recalculate, a sign-in that went through), each thing by
     *  the name it has now and without the ones deleted since; null for none. */
    void arm(const std::shared_ptr<const selectionctx::Snapshot>& sent);
    /** The armed parts become the ones the request now going out carries. */
    void beginRequest();
    /** What the request in flight carries, for a notice to keep; null for none. */
    std::shared_ptr<const selectionctx::Snapshot> snapshot() const;
    /** Marks `m` (the user message just added) with the selection it carries. */
    void stamp(AIChatComponent::MessageData& m) const;
    /** The block for the request in flight, then `field`. */
    juce::String wrap(const juce::String& field) const { return selectionctx::build(current_, field); }

    /** Moves the keys on after the chip `index` of `group` left: the next chip on the line, else the request field. */
    void focusAfterRemoval(ChipGroup group, int index);
    /** The chip texts, for test mode. */
    juce::String chipTexts() const { return chipRow->texts(); }

    /** What the app hears about the point chips; each is empty when nothing listens. */
    struct PointHooks {
        std::function<void()> requested;    ///< "Point at something" was picked in the + menu: start Point.
        std::function<void()> toggle;       ///< The Point key: start Point, or leave it.
        std::function<void(int)> removed;   ///< A point chip's x (or Backspace): the point's number.
        std::function<void(int, bool)> lit; ///< The pointer or keys came onto (or left) the point's chip.
        std::function<void(bool)> sent;     ///< A message went out; true when it carries points.
        std::function<void()> cleared;      ///< A new or restored chat: every point is gone.
    };
    PointHooks points;
    /** The lowest number (1 to 9) no chip holds, or 0 when all nine are taken. */
    int nextPointNumber() const;
    /** How many point chips the field holds. */
    int pointCount() const noexcept { return (int)points_.size(); }
    /** Puts a point chip (`number` 1 to 9, `full` its words) with the selection chips; false when it cannot be one. */
    bool addPoint(int number, const juce::String& full);
    /** Takes the chip of point `number` away (the app removed it); the keys move on as for an x. */
    void removePoint(int number);
    /** The point chips as "1:Filter, Reverb|2:Bass", for test mode. */
    juce::String pointTexts() const;
    /** What the + menu can offer from the app; each is empty when nothing is wired (the menu then shows a disabled
     *  line). */
    struct PresetChoice {
        juce::String name, category, detail; ///< `detail`: "modules: Saw, Filter", for the block only
    };
    struct SoundChoice {
        juce::String name, detail; ///< the file name ("kick_09.wav") and "one-shot, 0.4 s, Drums"
    };
    struct ContextSources {
        std::function<std::vector<PresetChoice>()> presets;
        std::function<std::vector<SoundChoice>()> favouriteSounds;
        std::function<std::vector<SoundChoice>(const juce::String& query, int limit)> searchSounds;
        std::function<void()> openSoundBrowser;
        std::function<std::optional<SoundChoice>(const juce::String& path)> soundAt; ///< what the index knows of a file
    };
    ContextSources sources;

    /** The most parts the + menu adds to one message. */
    static constexpr int kMaxAdded = ChatPins::kMax;
    /** Adds a preset or a sample chip (several allowed, in the order added; none twice); false when it was there, has
     *  no name or the cap is reached. The keys go to the request field. */
    bool addPreset(const juce::String& name, const juce::String& detail = {});
    bool addSample(const juce::String& name, const juce::String& detail = {});
    /** Adds the whole-project chip (at most once). */
    bool addWholeProject();
    /** Pins the card, track or clip the + menu or an @ name picked, as the right-click menu does. */
    void addPin(const namelinks::PartRef& picked);
    /** The pinned chips' words, "|" between them, for test mode. */
    juce::String pinTexts() const;
    /** The ids (selectionctx::Part::id) of everything the message going out or in flight was sent with. */
    juce::StringArray sentIds() const;
    /** The things added by name (ChatPins.h). */
    ChatPins pins;
    /** A drag from elsewhere in the app is at `screen` (none: it ended): lights the request field and returns true
     *  while it is over it. */
    bool dragOverField(std::optional<juce::Point<int>> screen);
    /** Another project is open: every pin goes, and nothing of the old one is sent again. */
    void projectReplaced();
    /** What the request in flight carried was another project's. */
    void forgetSent();
    /** The added chips as "Preset: Night Bass|Sample: kick_09.wav", for test mode. */
    juce::String addedTexts() const;
    /** True when the message about to go (or in flight) carries the whole project: it routes as an edit request. */
    bool carriesProject() const;
    /** Takes the + button's room off the left of the input row `row` and places it there; the field gets the rest. */
    void placeAddContext(juce::Rectangle<int>& row);
    std::unique_ptr<AddContextButton> addContext;
    /** Places the row of the + button and the request field, and the outline a drag over it lights. */
    void placeInputRow(juce::Rectangle<int> row);
    /** The request field takes audio files, browser sounds and earlier AI cards (ChatFieldDrop); typing @ and a name
     *  adds a chip. */
    std::unique_ptr<ChatDropOutline> outline;
    std::unique_ptr<ChatFieldDrop> drop; // what the panel's drag-and-drop calls reach
    std::unique_ptr<ChatAtNames> atNames;

    AIChatComponent& chat;
    std::unique_ptr<ChatChipRow> chipRow;

private:
    void timerCallback() override { poll(); }
    void sync();
    void focusField();
    bool isHidden(const selectionctx::Part& part) const;
    bool liveWasShown() const; // false: a selection made since the last read has no chip yet
    void relight(int index);
    void lightPins(std::vector<selectionctx::Part> now);
    std::vector<chipgroups::Item> listItems() const;
    void removeListed(const juce::String& key);
    void removeAllListed();
    void refreshList();
    void closeList();
    juce::Component* listReturnFocus();
    ChatChipRow::Entry pinEntry(const chipgroups::Group& group) const;
    ChatChipRow::Entry liveEntry(const selectionctx::Part& part) const;
    void unpin(const selectionctx::Part& pin);
    void clearPins();
    bool keepsPins() const;
    void sayFull();
    void installContextMenu();
    void installFieldContext();
    bool addPart(const std::optional<selectionctx::Part>& part);
    std::vector<ChatChipRow::Entry> entries() const;

    std::function<selectionctx::Snapshot()> provider_;
    selectionctx::Snapshot live_;
    selectionctx::Snapshot shown_;
    using Source = chipgroups::Source;
    std::vector<Source> from_;                   // where each part of shown_ came from, in step with it
    std::vector<chipgroups::Group> groups_;      // one per chip, in the order drawn
    struct ListPopover;                          // the open list's popover (AIChatComponentSelectionGroups.cpp)
    std::shared_ptr<ListPopover> list_;          // made on the first open
    std::vector<selectionctx::Kind> listLive_;   // live kinds "+n" had hidden when the list opened
    std::optional<selectionctx::Kind> listFrom_; // the group whose chip opened the list; none for "+n"
    std::vector<selectionctx::Part> pinsShown_;  // the pins as last read
    juce::StringArray dropped_;                  // unpinned but still selected: not shown until selected afresh
    std::optional<selectionctx::Part> keyPin_;   // the control the key named last: a second press takes it off again
    juce::StringArray keyAdded_;                 // what the key pinned: it takes off no other pin
    std::vector<selectionctx::Part> points_;     // the boxes drawn, by number
    int litPoint_ = 0;                           // the point whose chip is hovered or has the keys, 0 none
    std::vector<selectionctx::Part> litPins_;    // the pins whose chip or list row is hovered or has the keys
    std::vector<selectionctx::Part> hidden_;     // a kind sent or removed, at the value it had then
    selectionctx::Snapshot armed_;
    selectionctx::Snapshot current_;
    int asks_ = 0;
};

} // namespace synth
