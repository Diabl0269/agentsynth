// EqTrackListRow.h -- one line of the EQ list (docs/layout/visualizers.md#the-track-list): an EQ to edit on the left,
// a channel to compare with on the right.
#pragma once

#include "EqDirectory.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/ModuleViews/EQCompare/EQCompareModel.h"
#include "UI/ModuleViews/EQScan/EqClashCount.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class MixerEqThumbnail;

/** The widths every line and the header share. */
struct EqTrackListColumns {
    static constexpr int kEdit = 220;
    static constexpr int kPower = 26;
    static constexpr int kTick = 42;
    static constexpr int kCount = 26; // how often the track clashes, once the song was scanned
    static constexpr int kPadLeft = 12;
    /** Where the tick boxes of a list `width` wide are centred. */
    static int tickCentre(int width) { return kEdit + (width - kEdit - kTick - kCount) / 2 + kTick / 2; }
};

/** A press on it also moves the list's cursor, whichever button it was; only the left one clicks. Never a Tab stop. */
template <class Base>
class EqTrackListPart : public Base {
public:
    template <class... Args>
    explicit EqTrackListPart(Args&&... args)
        : Base(std::forward<Args>(args)...) {
        this->setWantsKeyboardFocus(false);
        this->setMouseClickGrabsKeyboardFocus(false);
    }
    std::function<void()> onPress;
    void mouseDown(const juce::MouseEvent& e) override {
        if (onPress)
            onPress();
        if (!e.mods.isPopupMenu())
            Base::mouseDown(e);
    }
};

/** The square of the Compare column: a tick, or a dash while only some of a folder's channels are ticked. */
class EqTickBox : public juce::ToggleButton {
public:
    using Tick = EQCompareModel::Tick;
    EqTickBox();
    /** `fill` is the box's colour once ticked. */
    void setTick(Tick tick, juce::Colour fill, bool animate);
    Tick getTick() const noexcept { return tick_; }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    Tick tick_ = Tick::Off;
    juce::Colour fill_;
    KeyedPointTween ease_{*this}; // x: the tick's opacity, y: the dash's
};

class EqTrackListRow : public juce::Component {
public:
    /** What its Compare cell holds. */
    enum class Cell { Empty, Editing, Box };
    struct Look {
        EqDirectoryRow row;
        bool edited = false;
        bool sentence = false; // the "Playing at the same time" line: plain text, no dot
        Cell cell = Cell::Empty;
        EQCompareModel::Tick tick = EQCompareModel::Tick::Off;
        juce::String cannotCompare; // why the box is disabled; empty: it is not
        juce::String cannotAdd;     // why Add EQ is disabled; empty: it is not
        juce::String query;         // the filter's text, marked in the name
        EqClashCount::Look clashes; // no count while it is 0

        bool operator==(const Look&) const = default;
    };

    EqTrackListRow();
    ~EqTrackListRow() override;

    /** `eq` is the EQ the row edits, null when it edits none. The row keeps the node alive until the next setLook() or
     *  letGo(). */
    void setLook(const Look& look, juce::AudioProcessorGraph::Node::Ptr eq, bool animate);
    const Look& getLook() const noexcept { return look_; }
    /** Stops listening to the EQ and drops its node. The row keeps its drawing until the next setLook(). */
    void letGo();
    juce::AudioProcessorGraph::Node* getEqNode() const noexcept { return eq_.get(); }

    /** The list's keyboard cursor is on this row. */
    void setCursor(bool on);
    bool hasCursor() const noexcept { return cursor_; }

    std::function<void()> onPress;
    std::function<void()> onEdit;
    std::function<void()> onPower;
    std::function<void()> onAdd;
    std::function<void()> onTick;
    std::function<void()> onPlaces;

    juce::Button& getNameButton() noexcept { return name_; }
    juce::Button& getPowerButton() noexcept { return power_; }
    juce::Button& getAddButton() noexcept { return add_; }
    EqTickBox& getTickBox() noexcept { return box_; }
    EqClashCount& getCount() noexcept { return count_; }
    /** The count is there to press; false while it fades out. */
    bool showsCount() const { return countShown_.isShown(); }
    MixerEqThumbnail& getCurve() noexcept { return *curve_; }
    bool isEqOff() const;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    // A button that paints nothing: the row draws what is under it.
    struct Area : juce::Button {
        Area()
            : juce::Button({}) {}
        void paintButton(juce::Graphics&, bool, bool) override {}
    };

    bool editsOne() const { return look_.row.eq().isNotEmpty(); }
    bool canTakeAnEq() const;
    juce::Rectangle<int> nameCell() const;
    void bindCurve(juce::AudioProcessorGraph::Node::Ptr eq, bool animate);
    void refreshWords();
    void refreshHover();
    void refreshPower();
    void paintName(juce::Graphics& g, juce::Rectangle<int> cell);
    juce::String detail() const;

    Look look_;
    juce::AudioProcessorGraph::Node::Ptr eq_; // before curve_, so the module outlives what listens to it
    std::unique_ptr<MixerEqThumbnail> curve_;
    EqTrackListPart<Area> name_;
    EqTrackListPart<Area> power_;
    EqTrackListPart<TextLinkButton> add_{"Add EQ", juce::Justification::centredRight, TextLinkRole::Link};
    EqTrackListPart<EqTickBox> box_;
    EqTrackListPart<EqClashCount> count_;
    bool cursor_ = false;
    FadeAmount hover_{*this};
    FadeAmount wash_{*this};
    FadeAmount edited_{*this};
    FadeAmount powerShown_{*this};
    FadeAmount curveShown_{*this};
    FadeVisibility addShown_{&add_};
    FadeVisibility boxShown_{&box_};
    FadeVisibility countShown_{&count_};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqTrackListRow)
};

} // namespace synth::ui
