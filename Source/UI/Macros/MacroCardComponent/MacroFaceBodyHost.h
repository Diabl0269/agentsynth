#pragma once

// MacroFaceBodyHost: a folded macro card as the host of its face's card body. The body's controls belong to several
// member modules, so every per-control call carries the item's own node: the host routes each control's menu and marks
// to that node, as the member's own module card would. It lives exactly as long as the body, so nothing it keeps about
// a member outlives the member's controls. docs/layout/macro-cards.md#a-folded-macro-with-a-face.
// Include this header only where a host is built or driven (the MacroFace units); never from a widely included header.

#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Graph/CardBody/CardBodyHost.h"
#include "UI/Graph/ModuleComponent/ModRingFades.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include <map>
#include <memory>
#include <optional>
#include <vector>

class GraphEditor;
class MacroCardComponent;

namespace synth::ui {
struct SnapshotControl;
}

namespace synth {

class MacroFaceBodyHost final
    : public CardBodyHost
    , private juce::MouseListener {
public:
    MacroFaceBodyHost(MacroCardComponent& card, GraphEditor& editor);
    ~MacroFaceBodyHost() override;

    /** A control the body built, with the parameter it binds and the member node that owns it. */
    struct Control {
        juce::Component* widget = nullptr;
        juce::RangedAudioParameter* param = nullptr;
        NodeID node;
        juce::String kind; ///< "knob", "choice" or "switch": what a screen reader says it is.
    };
    const std::vector<Control>& controls() const noexcept { return controls_; }
    /** The controls that show a member's parameter, for the snapshots that may drive it. */
    std::vector<ui::SnapshotControl> snapshotControls() const;

    // ---- The control menu (MacroFaceMenu.cpp) ----------------------------------------------------------------
    /** Opens the menu of the control `from` is or sits in; false when it is no face control. `screenAnchor` puts the
     *  menu beside a control (the menu key) instead of at the pointer. */
    bool showControlMenu(juce::Component* from, std::optional<juce::Rectangle<int>> screenAnchor);
    /** The face control that is or holds `within`, on the member module it belongs to. */
    std::optional<ui::asksynthy::ControlRef> controlAt(const juce::Component& within) const;

    // ---- What is drawn over the controls (MacroFaceMarks.cpp) ------------------------------------------------
    /** Keeps the tooltips the card just gave its controls under the mapping and automation lines. */
    void controlsNamed();
    /** One step of the face's modulation rings: fades follow the routings and each ring whose drawing changed is
     *  repainted. True when something was. */
    bool tickRings();
    void paintRings(juce::Graphics& g);
    /** Reads the mappings and automation lanes of the member nodes and updates badges, markers and tooltips. */
    void refreshMarks();
    void paintMarks(juce::Graphics& g, NodeID armedNode, const juce::String& armedParamId, double armedSinceMs);
    void repaintArmed(NodeID armedNode, const juce::String& armedParamId);

    juce::Component& hostComponent() override;
    NodeID ownNode() const override { return NodeID(); }
    void updateLayout() override;
    bool updateLayoutGliding() override;
    void hostResized() override;
    void moduleResized() override;
    void moduleContentChanged() override;
    void glideCableEnds() override;
    void beginCableEndGlide(bool unfolding) override;
    void syncPortAccessibility() override;
    std::optional<int> parkedDotChannelAt(juce::Point<int> local) const override;
    bool refusesEdit() const override;
    void bindLearnableControl(juce::Component& control, juce::RangedAudioParameter* param, NodeID node,
                              bool includeChildren) override;
    void registerLearnable(juce::Component& control, juce::RangedAudioParameter* param, NodeID node) override;
    void listenToMouse(juce::Component& control, NodeID node, bool includeChildren) override;
    void wireKnobGestures(juce::Slider& control, ui::CardControlGestures& gestures, juce::RangedAudioParameter* param,
                          NodeID node) override;
    void addSlider(juce::Slider& slider, juce::RangedAudioParameter& param, juce::Label&, NodeID node) override;
    void addCombo(juce::ComboBox& combo, juce::RangedAudioParameter& param, juce::Label&, NodeID node) override;
    void addComboCaption(juce::Label& caption, NodeID node) override;
    void addToggle(juce::ToggleButton& toggle, NodeID node) override;
    void polyPillClicked(NodeID node, bool poly) override;
    void toggleMacroPolarity(NodeID node, int macroIndex) override;

private:
    class State; // the test-mode readout, a hidden child of the card
    /** One member node's learnable controls and ring fades. */
    struct Member {
        NodeID node;
        ui::MidiLearnableRegistry registry;
        std::unique_ptr<ui::ModRingFades> fades;
    };
    Member& member(NodeID node);
    void mouseDown(const juce::MouseEvent& e) override;
    /** The visible knob or fader of `node` that the modulation channel `channel` drives, or null. */
    const Control* ringedControl(NodeID node, int channel) const;
    /** The members' modulation, with what the moving rings of the snapshots add. */
    const std::vector<ModulationDisplayInfo>& ringInfos();

    MacroCardComponent& card_;
    GraphEditor& editor_;
    std::vector<Control> controls_;
    std::map<juce::uint32, Member> members_;
    std::vector<ModulationDisplayInfo> ringInfos_;
    std::unique_ptr<ui::AutomatedMarkerTicker> ticker_;
    std::unique_ptr<juce::Component> state_;
};

} // namespace synth
