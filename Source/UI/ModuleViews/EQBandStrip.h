#pragma once

#include "EQBandChip.h"
#include "EQCurveComponent.h"
#include "UI/Layout/ArrowKeyNavigation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <vector>

namespace synth::ui {

template <typename T>
class KeyedTween;
class EQChipDeleteCross;
class FadeVisibility;

/** The chips under an EQ curve: one per band that is on or switched off and kept (dimmed, dashed), in band order, and a
 * + chip pinned at the right edge of the first row that adds a band (it never moves as chips are added; keyboard order
 * still ends on it). Left/Right between chips also select that band; the cross on the chip under the pointer or holding
 * focus, Delete on a focused chip, or right-click > Delete band removes it. A chip is tinted by the band's kind;
 * pressing it selects the band on the curve, and the selection follows the curve both ways. Chips glide to their new
 * places when bands pass each other in frequency, and wrap to further rows when the width asks for it. Slot identity
 * stays the band index: the order is for display only. The selected chip opens to hold the power and headphones buttons
 * (getPowerButton, getSoloButton); Alt-click on any chip switches it on or off. Units: EQBandStrip.cpp,
 * EQBandChip.cpp. */
class EQBandStrip
    : public juce::Component
    , private EQCurveComponent::Listener {
public:
    explicit EQBandStrip(EQCurveComponent& curve);
    ~EQBandStrip() override;

    /** How far the strip's bounds reach past its rows of chips, up and to the left: the room for the delete cross. */
    static constexpr int kCrossOverhang = 4;
    /** The height the rows of chips need at `width` with any one of them open: picking a band never changes it, nor
     *  which row a chip is on. */
    int heightForWidth(int width) const;
    /** Places the rows of chips at `rows`; a host uses this, not setBounds, which would leave the cross no room. */
    void setRowsBounds(juce::Rectangle<int> rows) {
        setBounds(rows.withLeft(rows.getX() - kCrossOverhang).withTop(rows.getY() - kCrossOverhang));
    }
    /** Called when the chips now need a different height at the current width, so the host can re-lay itself out. */
    std::function<void()> onPreferredHeightChanged;

    void resized() override;
    bool hitTest(int x, int y) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    /** The delete cross: hidden unless a chip is under the pointer or holds focus. */
    juce::Button& getDeleteCross() const;

    /** The bands as shown, left to right and top to bottom (not counting the + chip). */
    std::vector<int> getChipBands() const;
    /** Chip of band `band`, or null; the + chip is addChip(). */
    juce::Button* getChip(int band) const;
    juce::Button* getAddChip() const;
    /** The bands a cable's dot sits on (their chips cut a gap for it); kept for chips made later. */
    void setBadgedBands(std::vector<int> bands);
    /** The power and headphones buttons; they sit in the selected chip and stay the same objects as it changes. */
    juce::Button& getPowerButton() const;
    juce::Button& getSoloButton() const;
    /** Tests: each chip glides on its own tween (key: band index, kAddKey for the + chip, 1000 + band for a leaving
     * chip). */
    KeyedTween<juce::Rectangle<float>>* getGlideForTest(int key) const noexcept;
    void forceAnimateForTest(bool force);
    bool isGlideAnimatingForTest() const;
    void stepGlideForTest(double ms);
    void completeGlideForTest();
    /** Tests: set, a chip's right-click calls this with its band instead of opening the menu. */
    std::function<void(int)> chipMenuForTest;

    /** Test mode: `chips` (each chip's label, left to right, "7 Bell"), `selectedBand` (1-based, 0 for none),
     * `selectedCount` (how many bands are selected) and the curve's `bandCount`, `soloBand`, `soloRing`,
     * `othersDimmed`, `freqHz`, `gainDb`, `q`. Reached through synth::testmode::setStateProvider (the constructor), so
     * this header stays free of TestModeStateSource.h. */
    void addTestModeState(juce::DynamicObject& into) const;

private:
    using Chip = EQBandChip;
    struct Place {
        int key; // band index, or kAddKey
        juce::Rectangle<int> bounds;
    };
    static constexpr int kAddKey = ParametricEQModule::kMaxBands;
    static constexpr int kLeavingKeyBase = 1000;

    void eqCurveChanged() override;
    std::vector<int> shownBandsInOrder() const;
    void stepChipFocus(int fromKey, bool right);
    void showChipMenu(int band);
    void makeIconButtons();
    void hostIconButtons();
    void deleteFromChip(int band);
    bool forwardKeyToCurve(int band, const juce::KeyPress& key);
    std::vector<Place> layoutFor(int width) const;
    int rowsWidth() const { return getWidth() > 0 ? getWidth() - kCrossOverhang : 1000; }
    void makeDeleteCross();
    juce::Rectangle<int> crossBoundsFor(const Chip& chip) const;
    int bandAt(juce::Point<int> point) const;
    void followPointer(const juce::MouseEvent& e);
    void chipFocusChanged();
    void updateCross();
    void deleteFromCross();
    Chip* chipForKey(int key) const;
    void refresh();
    void placeChips(bool animate);
    void retireChip(int band, std::unique_ptr<Chip> chip);
    void pruneLeaving();
    void applyDrawnBounds();

    EQCurveComponent& curve_;
    std::map<int, std::unique_ptr<Chip>> chips_;
    std::unique_ptr<Chip> addChip_;
    std::vector<int> badged_;
    std::unique_ptr<EQChipIconButton> power_;
    std::unique_ptr<EQChipIconButton> solo_;
    std::map<int, std::unique_ptr<Chip>> leaving_;
    std::map<int, juce::Rectangle<float>> leavingRest_;
    std::map<int, juce::Rectangle<int>> resting_;
    struct Glide;
    std::unique_ptr<Glide> glide_;
    ArrowKeyNavigation arrows_;
    int lastHeight_ = 0;
    std::unique_ptr<EQChipDeleteCross> cross_;
    std::unique_ptr<FadeVisibility> crossFade_;
    int crossBand_ = -1; // the chip the cross is on
    int hoverBand_ = -1;
    int focusBand_ = -1;
    bool focusLeads_ = false;
    bool settling_ = false; // a cross delete is still moving chips
    bool deletePending_ = false;
    bool closing_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQBandStrip)
};

} // namespace synth::ui
