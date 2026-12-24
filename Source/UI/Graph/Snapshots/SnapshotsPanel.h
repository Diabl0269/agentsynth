#pragma once

// SnapshotsPanel.h -- the floating panel of a card's snapshots: Add snapshot, the map with the ring, and the ring's own
// knobs. It is a child of the canvas, not a popover: it stays open while the card's knobs are turned, takes cables and
// follows its card. SnapshotsCard owns it and moves it. Message thread only. See docs/modules/snapshots.md.
#include "SnapshotListAdapter.h"
#include "UI/Graph/ModuleComponent/CardKnobSlider.h"
#include "UI/Graph/ModuleComponent/ModRingFades.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace synth::ui {

class ModDotButton;
class SnapshotsCard;

class SnapshotsPanel final
    : public juce::Component
    , public KeyboardContextMenuProvider {
public:
    static constexpr int kBodyWidth = 278;
    static constexpr int kBodyHeight = 320;
    /** The room round the body for the pointer and the shadow. */
    static constexpr int kMargin = 14;
    static constexpr int kArrow = 9;
    static constexpr int kAxes = 3;

    explicit SnapshotsPanel(SnapshotsCard& owner);
    ~SnapshotsPanel() override;
    void detach(bool processorAlive);

    /** Which side of the body the pointer is on, and how far down it points. */
    void setPointer(bool onLeftSide, float y);
    juce::Path outline() const;

    /** Re-reads the list, the ring and the 3D switch; `animate` false lands every part at once. */
    void sync(bool animate = true);
    void poll();
    /** One ring frame; true when it repainted. */
    bool tickRings();
    /** Automation or the ring's modulation moved snapX, snapY or snapZ. */
    bool reflect(const juce::AudioProcessorParameter& param, float normalized);
    void focusMap();
    /** Lights the dot a knob edit went to for a moment. */
    void flash(int index);

    // ---- actions ----
    /** A new snapshot of the knobs as they are, with the ring on it: one undo step. -1 when the list is full. */
    int addSnapshot(std::optional<juce::Point<float>> at = {});

    // ---- the ring's knobs ----
    CardKnobSlider& knob(int axis) { return *knobs_[(size_t)axis]; }
    const CardKnobSlider& knob(int axis) const { return *knobs_[(size_t)axis]; }
    /** The knob is part of what the panel shows (or fades in). */
    bool isKnobShown(int axis) const;
    juce::RangedAudioParameter* param(int axis) const { return params_[(size_t)axis]; }
    ModDotButton* modDotButton(int axis) const;
    void setDropAxis(int axis);

    MorphMap& map() noexcept { return map_; }
    SnapshotListAdapter& adapter() noexcept { return adapter_; }
    ShapeMapController& controller() noexcept { return *controller_; }
    juce::TextButton& addButton() noexcept { return add_; }
    juce::Button& closeButton() noexcept { return close_; }
    juce::ToggleButton& depthToggle() noexcept { return depth_; }
    juce::String statusText() const { return status_.getText(); }
    bool isHintShown() const { return hintFade_.isShown(); }
    /** The controls Tab walks now, in order. */
    std::vector<juce::Component*> tabStops();

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    bool hitTest(int x, int y) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool showContextMenuForKeyboardFocus() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::Rectangle<int> body() const;
    void buildKnobs();
    void wireMap();
    void syncStatus();
    void syncModDots();
    void pushStripModulation();
    juce::Point<float> placeForNew() const;
    juce::Point<float> freeSpot() const;
    juce::Point<float> landingPoint(int axis) const;
    void refreshMarks();
    void paintRings(juce::Graphics& g);
    void paintLandingDots(juce::Graphics& g);
    int axisOf(const juce::Component& component) const;

    SnapshotsCard& owner_;
    SnapshotListAdapter adapter_;
    juce::Label title_, status_, hint_;
    IconButton close_;
    juce::TextButton add_;
    MorphMap map_;
    std::array<std::unique_ptr<CardKnobSlider>, kAxes> knobs_;
    std::array<juce::Label, kAxes> captions_;
    juce::ToggleButton depth_{"3D"};
    std::array<juce::RangedAudioParameter*, kAxes> params_{};
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, kAxes> attachments_;
    std::unique_ptr<juce::ButtonParameterAttachment> depthAttachment_;
    std::array<std::unique_ptr<ModDotButton>, kAxes> dots_;
    std::unique_ptr<ShapeMapController> controller_;
    MidiLearnableRegistry registry_;
    std::unique_ptr<AutomatedMarkerTicker> markerTicker_;
    ModRingFades rings_{*this};
    FadeAmount flash_{*this};
    int flashed_ = -1;
    double flashUntilMs_ = 0.0;
    FadeVisibility mapFade_{&map_};
    FadeVisibility hintFade_{&hint_};
    std::unique_ptr<FadeVisibility> knobFade_, depthFade_;
    int seenGeneration_ = -1;
    bool seen3D_ = false;
    juce::String dotSignature_;
    int dropAxis_ = -1;
    bool pointerLeft_ = true;
    float pointerY_ = 40.0f;
    bool alive_ = true; // false once the processor may be gone
};

} // namespace synth::ui
