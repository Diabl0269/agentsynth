// MacroFaceBodyHost.cpp -- the macro card answering for its face's card body.
#include "MacroFaceBodyHost.h"
#include "MacroCardComponent.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/PolarityMenuItem.h"
#include "UI/Graph/CardWidgets/CardControlGestures.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/Snapshots/SnapshotKnobDisplay.h"

namespace synth {

// Test mode's view of the face (id `faceState`): a 1x1 child of the card that draws and takes nothing.
class MacroFaceBodyHost::State final
    : public juce::Component
    , public testmode::StateSource {
public:
    explicit State(MacroFaceBodyHost& host)
        : host_(host) {
        setComponentID("faceState");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setBounds(0, 0, 1, 1);
    }
    void addTestModeState(juce::DynamicObject& into) const override;

private:
    MacroFaceBodyHost& host_;
};

MacroFaceBodyHost::MacroFaceBodyHost(MacroCardComponent& card, GraphEditor& editor)
    : card_(card)
    , editor_(editor)
    , state_(std::make_unique<State>(*this)) {
    card_.addAndMakeVisible(*state_);
}

MacroFaceBodyHost::~MacroFaceBodyHost() = default;

juce::Component& MacroFaceBodyHost::hostComponent() { return card_; }

void MacroFaceBodyHost::updateLayout() { card_.faceContentChanged(); }

bool MacroFaceBodyHost::updateLayoutGliding() {
    card_.faceContentChanged();
    return false;
}

void MacroFaceBodyHost::hostResized() { card_.resized(); }

void MacroFaceBodyHost::moduleResized() { card_.faceResized(); }

void MacroFaceBodyHost::moduleContentChanged() { card_.faceCableEndsMoved(); }

void MacroFaceBodyHost::glideCableEnds() { card_.faceCableEndsMoved(); }

bool MacroFaceBodyHost::refusesEdit() const { return card_.faceRefusesEdit(); }

// The modulation gestures (amount drag, mod dot, cable pickup) are not offered on a face; a drag and a scroll still
// wait out a project reveal, as on the member's own card.
void MacroFaceBodyHost::wireKnobGestures(juce::Slider&, ui::CardControlGestures& gestures, juce::RangedAudioParameter*,
                                         NodeID) {
    gestures.refusesEdit = [this] { return refusesEdit(); };
}

// Empty: a face has no More controls row (CardBodyPlan::forFace drops it), so nothing unfolds.
void MacroFaceBodyHost::beginCableEndGlide(bool) {}

// Empty: a face's jacks are the macro's own ports, whose names say no member's polarity.
void MacroFaceBodyHost::syncPortAccessibility() {}

// Empty: a face's controls take no modulation cable, so no mod dot is ever parked.
std::optional<int> MacroFaceBodyHost::parkedDotChannelAt(juce::Point<int>) const { return std::nullopt; }

// Empty: the module card keeps captions for its own layout pass; here the body owns and places them.
void MacroFaceBodyHost::addComboCaption(juce::Label&, NodeID) {}

// Empty: a face leaves member "poly" items out (macro_face::faceResolver); the card has its own pill.
void MacroFaceBodyHost::polyPillClicked(NodeID, bool) {}

// The same one undo step a member card's chip takes; the face's own chips and readings then follow it.
void MacroFaceBodyHost::toggleMacroPolarity(NodeID node, int macroIndex) {
    juce::Component::SafePointer<MacroCardComponent> card(&card_);
    synth::toggleMacroPolarity(editor_, editor_.getUndoManager(), node, macroIndex);
    if (card != nullptr && card->getCardBody() != nullptr)
        card->getCardBody()->refreshMacroNames();
}

MacroFaceBodyHost::Member& MacroFaceBodyHost::member(NodeID node) {
    auto& m = members_[node.uid];
    if (m.fades == nullptr) {
        m.node = node;
        m.fades = std::make_unique<ui::ModRingFades>(card_);
    }
    return m;
}

std::vector<ui::SnapshotControl> MacroFaceBodyHost::snapshotControls() const {
    std::vector<ui::SnapshotControl> controls;
    for (const auto& [uid, m] : members_)
        for (const auto& entry : m.registry.entries())
            if (entry.param != nullptr)
                controls.push_back({entry.component, entry.param, entry.paramId, entry.hosted, m.node});
    return controls;
}

void MacroFaceBodyHost::bindLearnableControl(juce::Component& control, juce::RangedAudioParameter* param, NodeID node,
                                             bool includeChildren) {
    control.addMouseListener(this, includeChildren);
    member(node).registry.add(control, param);
}

void MacroFaceBodyHost::registerLearnable(juce::Component& control, juce::RangedAudioParameter* param, NodeID node) {
    member(node).registry.add(control, param);
}

void MacroFaceBodyHost::listenToMouse(juce::Component& control, NodeID, bool includeChildren) {
    control.addMouseListener(this, includeChildren);
}

void MacroFaceBodyHost::addSlider(juce::Slider& slider, juce::RangedAudioParameter& param, juce::Label&, NodeID node) {
    controls_.push_back({&slider, &param, node, "knob"});
}

void MacroFaceBodyHost::addCombo(juce::ComboBox& combo, juce::RangedAudioParameter& param, juce::Label&, NodeID node) {
    controls_.push_back({&combo, &param, node, "choice"});
}

void MacroFaceBodyHost::addToggle(juce::ToggleButton& toggle, NodeID node) {
    controls_.push_back({&toggle, nullptr, node, "switch"});
}

// `rings`: each ringed control as "name:position", the drawn end of its ring; `badges` and `automated`: the controls
// carrying each mark, by parameter name.
void MacroFaceBodyHost::State::addTestModeState(juce::DynamicObject& into) const {
    juce::StringArray rings, badges, automated;
    const auto& infos = host_.editor_.getCachedModDisplayInfo();
    for (const auto& [uid, m] : host_.members_) {
        for (const auto& ring : m.fades->rings(infos, m.node))
            if (const auto* control = host_.ringedControl(m.node, ring.info.destChannelIndex))
                rings.add(control->param->getName(100) + ":" +
                          juce::String(
                              juce::jlimit(0.0f, 1.0f, restingValueOf(*control->param) + ring.info.modSignalValue), 3));
        for (const auto& e : m.registry.entries()) {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(e.param)) {
                if (e.mapped)
                    badges.add(ranged->getName(100));
                if (e.marker.isAutomated())
                    automated.add(ranged->getName(100));
            }
        }
    }
    into.setProperty("rings", rings.joinIntoString(", "));
    into.setProperty("badges", badges.joinIntoString(", "));
    into.setProperty("automated", automated.joinIntoString(", "));
}

} // namespace synth
