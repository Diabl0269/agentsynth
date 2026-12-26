#pragma once

#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/SpaceClaimingButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

// TransportRowFold (docs/timeline/transport.md#a-narrow-bar-folds): what the bar above the timeline does when its
// controls no longer fit. The controls are listed once, in the order they give way; the ones that do not fit shrink
// and fade out, giving up their room as they go, and the More button grows in, whose menu does everything they did.
// Adding a control to the bar is one add() call.
namespace synth::ui {

/** Which of `widths` (each with its gap, in the order they give way) fold so the rest fit `available`. Nothing folds
 *  while all fit; once anything does, `moreWidth` is kept for the More button. */
std::vector<bool> planTransportFold(const std::vector<int>& widths, int available, int moreWidth);

/** Puts `component` in its slot of a row: at `presence` 1 it fills `slot`; below that it keeps its full width, centred
 *  on the slot, and is scaled down to fit it; at 0 it takes no bounds. */
void placeInFoldSlot(juce::Component& component, juce::Rectangle<int> slot, int fullWidth, float presence);

/** The part of `length` a control at `presence` takes; rounded down so the parts never add up to more than the row. */
inline int foldPart(int length, float presence) { return (int)((float)length * presence); }

/** The More button: three dots, whose press opens the menu of what is folded. */
class TransportMoreButton : public SpaceClaimingButton<ToolbarButton> {
public:
    TransportMoreButton();
    bool paintsOwnGlyph() const override { return true; }
    void paintOwnGlyph(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour ink, bool lit) const override;
    void clicked() override;

    std::function<juce::PopupMenu()> buildMenu;
    /** A test replaces the real popup with a capture of the menu. */
    std::function<void(juce::PopupMenu&)> showMenuHook;
};

class TransportRowFold {
public:
    struct Control {
        juce::Component* component = nullptr;
        std::function<int()> width; // resting width plus the gap it takes with it
        std::function<void(juce::PopupMenu&)> addToMenu;
    };

    explicit TransportRowFold(juce::Component& host);
    ~TransportRowFold();

    /** In the order the controls give way, first first. */
    void add(Control control);
    /** Decides what folds in `available` px (the room left once the controls that never fold are taken out), fades the
     *  controls and the More button accordingly. Lay the row out from the presences right after. */
    void update(int available);
    /** True while `component` is folded away (also while it is still fading out). */
    bool isFolded(const juce::Component& component) const;
    bool isAnyFolded() const;
    /** How much of its room `component` takes now: 1 whole, 0 gone, in between while it arrives or leaves (never more
     *  than the room the staying controls leave it). 1 for a component that never folds. */
    float getPresence(const juce::Component& component) const;
    float getMorePresence() const;
    /** A fade moved on: the owner lays its row out again. */
    std::function<void()> onFrame;

    juce::Button& getMoreButton() noexcept { return *more_; }
    /** The width the More button needs, with its gap. */
    int getMoreWidth() const;
    /** The menu of the folded controls, in the order they stand on the bar (the reverse of the order they give way). */
    juce::PopupMenu buildMenu() const;

private:
    struct Entry {
        Control control;
        std::unique_ptr<FadeVisibility> fade;
        bool folded = false;
    };
    static void show(juce::Component& component, FadeVisibility& fade, bool shown);
    std::unique_ptr<FadeVisibility> makeFade(juce::Component& component);
    void shareLeavingRoom(int available);

    std::unique_ptr<TransportMoreButton> more_;
    std::unique_ptr<FadeVisibility> moreFade_;
    std::vector<std::unique_ptr<Entry>> entries_;
    float leavingShare_ = 1.0f;
    bool updating_ = false;
};

/** A menu row whose id is unique within `menu` (a zero id would be a row that does nothing). */
void addFoldedAction(juce::PopupMenu& menu, const juce::String& name, std::function<void()> action, bool enabled = true,
                     bool ticked = false);

} // namespace synth::ui
