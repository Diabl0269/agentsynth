// AllEqsEditLine.h -- the line above the All EQs curve: which EQ is edited, which channels it is compared with, the
// pickers that stand in for the hidden list, and Swap (docs/layout/visualizers.md#the-line-above-the-curve).
#pragma once

#include "EqDirectory.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/ModuleViews/EQCompare/EQCompareModel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <vector>

namespace synth::ui {

class EQCompareMenu;
class EqLineButton;
class EqTrackListHost;
class PopoverSlot; // UI/Layout/PopupHost.h

/** Message thread only. It holds no node: the Edit menu's curves let go through letGo(). */
class AllEqsEditLine
    : public juce::Component
    , private EQCompareModel::Listener {
public:
    static constexpr int kHeight = 26;
    static constexpr int kItemHeight = 24;
    static constexpr int kRoom = 34;         // with the gap above it
    static constexpr int kNarrowBelow = 500; // one chip below this, with the list hidden

    /** `host` must outlive this. */
    explicit AllEqsEditLine(EqTrackListHost& host);
    ~AllEqsEditLine() override;

    /** A key the Compare menu does not use; true when it was used. */
    std::function<bool(const juce::KeyPress&)> onMenuKey;
    /** Where the keys go when a menu's button has gone. */
    std::function<juce::Component*()> fallbackFocus;

    /** Compares through `model`; null closes the menus and keeps what the line shows until refresh(). */
    void followCompare(std::shared_ptr<EQCompareModel> model);
    /** Asks the host for the names again and shows what is true now. */
    void refresh();
    /** Call when the track list is shown or hidden: the pickers come and go with it, and open menus close. */
    void setListShown(bool shown);
    /** The Edit menu closes and lets go of every module. Before nodes leave the graph. */
    void letGo();

    /** The compared channels' names that have a chip now, in order. */
    juce::StringArray chipNames() const;
    juce::Component* item(const juce::String& componentId) const;
    juce::Component* openMenuContent() const;
    /** Tests: move the slides on by hand. */
    KeyedPointTween& getSlideForTest() noexcept { return slide_; }

    void resized() override { update(false); }
    void lookAndFeelChanged() override { placeItems(); }
    void parentHierarchyChanged() override { placeItems(); }

private:
    struct Item {
        std::unique_ptr<juce::Component> component;
        std::unique_ptr<FadeVisibility> fade;
        juce::Point<int> resting;
        KeyedPointTween::Key key = 0;
    };
    struct Placed {
        juce::String id;
        int width = 0;
    };

    void compareChanged() override { update(animates()); }
    bool animates() const;
    void update(bool animate);
    std::vector<Placed> contents();
    void lay(const std::vector<Placed>& wanted, bool animate);
    void placeItems();
    void handFocusOff(const std::vector<Placed>& wanted);
    juce::String editedName() const;
    juce::String swapTarget() const;
    void openEditMenu(juce::Component& trigger);
    void openCompareMenu(juce::Component& trigger);
    void closeMenus();

    Item& add(const juce::String& id, std::unique_ptr<juce::Component> component);
    EqLineButton& button(const juce::String& id);
    void buildFixedItems();

    EqTrackListHost& host_;
    std::shared_ptr<EQCompareModel> model_;
    EqDirectory directory_;
    juce::String edited_;
    bool listShown_ = true;
    bool shownOnce_ = false;
    std::map<juce::String, Item> items_;
    std::vector<juce::String> order_; // what is wanted, left to right
    KeyedPointTween slide_{*this};
    std::unique_ptr<EQCompareMenu> compareMenu_;
    std::unique_ptr<PopoverSlot> editMenu_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsEditLine)
};

} // namespace synth::ui
