#pragma once

// SnapshotsCard.h -- a card's Snapshots button and floating panel, and what the card's own code asks about them: where
// a cable on the ring ends, what the knobs show while snapshots drive them, which keys the panel takes. A
// ModuleComponent has one only when its module holds snapshots, a folded macro's card always. Message thread only. See
// docs/modules/snapshots.md.
#include "AudioEngine/ModulationRoutingTypes.h"
#include "SnapshotsHost.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class AppUndoManager;
class GraphEditor;
class ModuleBase;
class ModuleComponent;
class ShortcutManager;
struct ModulationTarget;

namespace synth {
class ModuleSnapshots;
}

namespace graph_editor_types {
struct VisibleCable;
}

namespace synth::ui {

class CardControlGestures;
class ModDotButton;
class MotionFramePump;
class SnapshotKnobDisplay;
class SnapshotsPanel;

/** The header button. A press on the live modulation dot over its corner is the card's, not the button's. */
class SnapshotsButton final : public CardIconToggle {
public:
    SnapshotsButton();
    std::function<bool()> dotIsLive;
    bool hitTest(int x, int y) override;
    /** The modulation dot's centre, in this component's coordinates: the chip's top right corner. */
    juce::Point<float> dotCentre() const;
    static constexpr float kDotRadius = 4.0f;
    static constexpr float kDotGap = 1.5f;
    static constexpr float kDotReach = 6.0f;
    /** A cable held over the button: outlined as a knob under a cable is. */
    void setDropTarget(bool target);
    void paintOverChildren(juce::Graphics& g) override;

private:
    bool dropTarget_ = false;
};

class SnapshotsCard final : private juce::ComponentListener {
public:
    /** Null for a module without snapshots. */
    static std::unique_ptr<SnapshotsCard> createFor(ModuleComponent& card);
    /** The host's card must exist, and outlive this. */
    explicit SnapshotsCard(std::unique_ptr<SnapshotsHost> host);
    ~SnapshotsCard() override;

    SnapshotsButton& button() noexcept { return button_; }
    /** `area` (the card) cut short of the button, for the title to be drawn in; all of it without `snapshots`. */
    static juce::Rectangle<float> titleArea(const SnapshotsCard* snapshots, juce::Rectangle<float> area);
    /** `cardPoint` is on a title the header has no room for. */
    bool cutsTitleAt(juce::Point<int> cardPoint) const;
    juce::Component& card() const noexcept { return card_; }
    /** Null on a macro's card. */
    ModuleComponent* moduleCard() const noexcept { return host_->moduleCard(); }
    SnapshotsHost& host() const noexcept { return *host_; }
    GraphEditor& editor() const noexcept;
    ModuleBase& module() const noexcept { return *map_.module; }
    ModuleSnapshots& snapshots() const noexcept { return *map_.snapshots; }
    AppUndoManager* undo() const noexcept;

    // ---- the panel ----
    bool isOpen() const noexcept { return open_; }
    void open(bool animate = true, bool focusMap = true);
    void close(bool animate = true, bool returnFocus = false);
    /** Null until the first open; hidden, not destroyed, by close(). */
    SnapshotsPanel* panel() const noexcept { return panel_.get(); }
    /** The panel's bodyHeight() changed: it grows downwards, and up only as far as the view's bottom edge makes it. */
    void panelHeightMoved();
    /** Before a card that is going for good hides itself: that is not a hide that closes the panel, whose cables and
     *  module may be gone; detach() takes the panel with the card. */
    void cardGoing();
    /** The editor is going, and the shared panel state before its cards: nothing here may reach for it again. */
    void panelsGone() { open_ = false; }
    /** The host's map may be another one now (the first snapshot, the last one's delete, an undo): an open panel goes
     *  over to it in place. Returns whether it was. */
    bool rebind();
    /** The panel shows the map as it is now: after an undo or a change made elsewhere. */
    void syncPanel();
    /** Draws an open panel again: what its knobs' rings point at changed. */
    void repaintPanel();
    /** Before the card lets go of its processor, which may already be freed. */
    void detach(bool processorAlive);
    /** The card's 15 Hz tick. */
    void poll();
    /** Esc and Cmd+W while the panel is open. */
    bool handleKey(const juce::KeyPress& key);
    /** Return on a panel knob: its modulation list, as on a card knob. */
    bool openModMenu(const juce::KeyPress& key, juce::Component& focused);
    /** The panel's place and size now, in the canvas' coordinates, with its shape. */
    juce::Path outlineOnCanvas() const;

    // ---- what the card's controls show ----
    /** True when the snapshots drive `param`, whose control only the display here may write. */
    bool reflect(const juce::AudioProcessorParameter* param, float normalized);
    SnapshotKnobDisplay& display() noexcept { return *display_; }
    /** The card's routings for its rings: those on the ring's own inputs stay with the panel, and each blended knob
     *  gets one that says how far the moving ring takes it from rest. */
    const std::vector<ModulationDisplayInfo>& ringInfos();
    /** The knob a stand-in channel of ringInfos() rings, or null. */
    juce::Slider* ringKnob(int channel) const;
    /** The value a blended knob rests at, 0..1; nullopt when snapshots do not drive it. `param` is null for a plugin's,
     *  whose `knob` says which it is. */
    std::optional<float> ringBase(const juce::AudioProcessorParameter* param, const juce::Slider& knob) const;
    /** One ring frame of the panel; true when it repainted. */
    bool tickRings();

    // ---- cables on the ring ----
    static bool isSnapTarget(const ModulationTarget& target);
    static constexpr int kAxes = 3;
    bool isSnapChannel(int channel) const;
    /** How many sources move the ring along `axis`. */
    int sourcesOn(int axis) const;
    /** The panel knob a cable on `channel` ends on, or null while it ends on the button. */
    juce::Slider* knobForChannel(int channel) const;
    /** That knob's bounds in the card's coordinates, at rest (whatever the panel's motion shows). */
    juce::Rectangle<int> knobBoundsOnCard(const juce::Slider& knob) const;
    juce::RangedAudioParameter* paramForChannel(int channel) const;
    /** Where a cable on that knob ends, in the card's coordinates; nullopt while it ends on the button. */
    std::optional<juce::Point<float>> landingOnCard(int channel) const;
    /** The panel's Tab stop on that knob's modulation dot, or null. */
    ModDotButton* modDotButton(int channel) const;
    /** The snap input the newest cable goes to, or -1: the one a drag on the button's dot changes. */
    int newestSnapChannel() const;
    /** The snap inputs whose cables end on the button now. */
    std::vector<int> parkedChannels() const;
    /** The slot the button's dot has in ModDotTabPanel on a macro's card, which parks nothing else. */
    static constexpr int kMacroParkedSlot = 0;
    /** The snap input of the panel knob under `cardPoint`, or -1. */
    int channelForPoint(juce::Point<int> cardPoint) const;
    bool isOverButton(juce::Point<int> cardPoint) const;
    /** A cable was let go on the button: opens the list of the ring's inputs, or says why it cannot end here. */
    void takeDrop(juce::AudioProcessorGraph::NodeID source, int sourceJack, juce::Point<int> screenPos);
    /** Connects a cable let go on one of the panel's knobs; false when `screenPos` is on none. A module card's own drop
     *  rules reach its knobs first. */
    bool connectAt(juce::AudioProcessorGraph::NodeID source, int sourceJack, juce::Point<int> screenPos);
    /** ModuleComponent::setModDropTargetChannel's channel: a panel knob's, the button's stand-in, or neither. */
    void setDropChannel(int channel);
    /** The channel of the panel knob `control` is (or, for a mod dot, belongs to), or -1. */
    int channelOfControl(const juce::Component* control) const;

    /** The cables on the ring that a folded macro draws no wire for, their source being inside it: only the dot where
     *  each would end is shown. Empty on a module's card. */
    std::vector<graph_editor_types::VisibleCable> undrawnCables() const;
    /** The dot at a cable's end: the wire's colour, dimmed while the port panel points at another cable. */
    static juce::Colour cableEndColour(GraphEditor& editor, const graph_editor_types::VisibleCable& cable);

    // ---- for the panel ----
    juce::AudioProcessorGraph::NodeID nodeId() const;
    juce::String title() const;
    /** Where a cable on the panel's knob ends, on the canvas. */
    juce::Point<float> landingOnCanvas(int axis) const;
    static float landingDotDiameter();
    /** A turn of, and a press on, the panel's modulation dot. */
    void stepSources(int axis, juce::Slider& knob, float delta);
    void openSources(int axis, ModDotButton& dot);
    void wireKnob(juce::Slider& knob, CardControlGestures& gestures, juce::RangedAudioParameter* param);
    /** What the panel's ring does not move, in words. */
    SnapshotsHost::LeftOut leftOut() const { return host_->leftOut(); }
    /** The first snapshot of a map that is yet to be made; false when the panel adds it itself. */
    bool addFirst(juce::Point<float> at);
    void removeAll() { host_->removeAll(); }
    const char* cannotSaveTip() const { return host_->cannotSaveTip(); }
    void showParamMenu(juce::RangedAudioParameter* param, std::optional<juce::Rectangle<int>> screenArea);
    void showMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenArea);
    const ShortcutManager* shortcuts() const;
    juce::ApplicationProperties* appProperties() const;
    juce::String armedParamId() const;
    double armedSinceMs() const;
    /** The cable ends are about to move: they glide from where they are. */
    void cableEndsWillMove();
    void cableEndsMoved();
    /** The ring moved or the list changed by hand: the card's knobs follow now, not on the next tick. */
    void followNow();
    void syncButton();
    /** False when there is nothing to save, as for a plugin that is not loaded. */
    bool hasKnobs() const { return host_->canSave(); }
    /** The card is about to destroy the controls of a plugin's parameters. */
    void controlsGoing();
    /** Steps the panel's growing or shrinking to `ms` after it began: no VBlank reaches an off-screen panel. */
    void stepMotionForTest(double ms) { motion_.stepForTest(ms); }
    /** Moves the keys to `target` (a card in a headless test records it instead). */
    void focus(juce::Component& target);

private:
    class ModuleHost;
    struct RetiredPanel;
    void componentMovedOrResized(juce::Component& component, bool moved, bool resized) override;
    void componentVisibilityChanged(juce::Component& component) override;
    void place(bool opening);
    void applyMotion(float alpha, float scale);
    void animate(bool in);
    void finishClose();
    bool followGlide();
    bool hasFocusInPanel() const;
    void readLanes();
    /** The value the sound has without its own cable's modulation. */
    float liveValueOf(const SnapshotKnobDisplay::Control& control) const;
    float buttonCentreY() const;
    juce::Point<int> buttonOnCanvas() const;
    juce::Image pictureNow();

    const std::unique_ptr<SnapshotsHost> host_;
    juce::Component& card_;
    SnapshotsHost::Map map_;
    SnapshotsButton button_;
    std::unique_ptr<SnapshotKnobDisplay> display_;
    std::unique_ptr<SnapshotsPanel> panel_;
    juce::VBlankAnimatorUpdater motionUpdater_;
    AnimationDriver motion_;
    std::unique_ptr<MotionFramePump> glide_;
    juce::Point<float> glideOffset_;
    float alpha_ = 1.0f, scale_ = 1.0f;
    bool open_ = false;
    bool onRight_ = true;
    std::vector<ModulationDisplayInfo> ringInfos_;
    int seenGeneration_ = -1;
    bool hasInputs_ = false; // the module had its snapshot inputs at that generation
    int flashedGeneration_ = -1;
    int topOffset_ = 0; // the panel body's top against the button's middle
    int placedHeight_ = 0;
    std::map<juce::uint32, std::set<juce::String>> automated_; // by node
    bool rebound_ = false;                                     // since the last poll
    bool detached_ = false;
};

} // namespace synth::ui
