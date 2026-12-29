// Concern: AppUndoManager's delta steps: one parameter value, the mixer pan law and one module position, each an edit
// already applied when its step is pushed.
#include "AppUndoManager.h"
#include "AppUndoManagerStepLabels.h"

namespace {

/**
 * @class ParameterChangeAction
 * @brief Undoable action for individual parameter value changes.
 */
class ParameterChangeAction : public juce::UndoableAction {
public:
    ParameterChangeAction(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                          const juce::String& paramId, float oldValue, float newValue)
        : graph(graph)
        , nodeId(nodeId)
        , paramId(paramId)
        , oldValue(oldValue)
        , newValue(newValue) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }
        if (auto* p = findParameter())
            p->setValueNotifyingHost(newValue);
        return true; // Always return true — node may not exist after structural undo
    }

    bool undo() override {
        if (auto* p = findParameter())
            p->setValueNotifyingHost(oldValue);
        return true;
    }

    int getSizeInUnits() override { return 1; }

    UndoableAction* createCoalescedAction(UndoableAction* nextAction) override {
        if (auto* next = dynamic_cast<ParameterChangeAction*>(nextAction)) {
            if (next->nodeId == nodeId && next->paramId == paramId) {
                return new ParameterChangeAction(graph, nodeId, paramId, oldValue, next->newValue);
            }
        }
        return nullptr;
    }

    juce::AudioProcessorGraph::NodeID getNodeId() const { return nodeId; }
    const juce::String& getParamId() const { return paramId; }

private:
    juce::RangedAudioParameter* findParameter() const {
        if (auto* node = graph.getNodeForId(nodeId)) {
            for (auto* param : node->getProcessor()->getParameters()) {
                if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(param)) {
                    if (p->paramID == paramId)
                        return dynamic_cast<juce::RangedAudioParameter*>(param);
                }
            }
        }
        return nullptr;
    }

    juce::AudioProcessorGraph& graph;
    juce::AudioProcessorGraph::NodeID nodeId;
    juce::String paramId;
    float oldValue;
    float newValue;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterChangeAction)
};

/**
 * @class MixerPanLawAction
 * @brief Undoable action for the project's mixer-pan-law setting (docs/mixer/mixer.md#pan-law).
 *
 * Same firstPerform-skips-the-already-applied-edit shape as ParameterChangeAction, but the payload
 * is a plain enum written through a caller-supplied setter rather than a graph parameter -- there is
 * no node to look up, so perform()/undo() can never fail to find their target.
 */
class MixerPanLawAction : public juce::UndoableAction {
public:
    MixerPanLawAction(std::function<void(synth::MixerPanLaw)> apply, synth::MixerPanLaw before,
                      synth::MixerPanLaw after)
        : apply(std::move(apply))
        , before(before)
        , after(after) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }
        apply(after);
        return true;
    }

    bool undo() override {
        apply(before);
        return true;
    }

    int getSizeInUnits() override { return 1; }

private:
    std::function<void(synth::MixerPanLaw)> apply;
    synth::MixerPanLaw before;
    synth::MixerPanLaw after;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerPanLawAction)
};

/**
 * @class PositionChangeAction
 * @brief Undoable action for module position changes on the canvas.
 */
class PositionChangeAction : public juce::UndoableAction {
public:
    PositionChangeAction(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId, int oldX, int oldY,
                         int newX, int newY, std::function<void()> postRestore)
        : graph(graph)
        , nodeId(nodeId)
        , oldX(oldX)
        , oldY(oldY)
        , newX(newX)
        , newY(newY)
        , postRestore(postRestore) {}

    bool perform() override {
        // Skip the first perform() since the position was already changed
        // by the user dragging on the canvas.
        if (firstPerform) {
            firstPerform = false;
            return true;
        }

        // On redo: apply new position
        return applyPosition(newX, newY);
    }

    bool undo() override {
        // On undo: apply old position
        return applyPosition(oldX, oldY);
    }

    int getSizeInUnits() override {
        return 64; // Small fixed size for position changes
    }

private:
    bool applyPosition(int x, int y) {
        if (auto* node = graph.getNodeForId(nodeId)) {
            node->properties.set("x", x);
            node->properties.set("y", y);
        }
        if (postRestore)
            postRestore();
        return true; // Always return true — node may not exist after structural undo
    }

    juce::AudioProcessorGraph& graph;
    juce::AudioProcessorGraph::NodeID nodeId;
    int oldX, oldY, newX, newY;
    std::function<void()> postRestore;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PositionChangeAction)
};

} // namespace

void AppUndoManager::recordParameterChange(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                                           const juce::String& paramId, float oldValue, float newValue) {
    // The firstPerform flag will skip the first perform() since the parameter
    // was already changed by the user.
    performAction(new ParameterChangeAction(graph, nodeId, paramId, oldValue, newValue),
                  undo_label::forParameter(graph, nodeId, paramId));
}

void AppUndoManager::recordMixerPanLawChange(std::function<void(synth::MixerPanLaw)> apply, synth::MixerPanLaw before,
                                             synth::MixerPanLaw after) {
    if (before == after)
        return;
    beginTransaction();
    // Same firstPerform convention as recordParameterChange above -- the caller already applied
    // `after` before calling this.
    performAction(new MixerPanLawAction(std::move(apply), before, after),
                  undo_label::fixed("Change pan law", undo_label::kValue));
}

void AppUndoManager::recordPositionChange(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                                          int oldX, int oldY, int newX, int newY, std::function<void()> postRestore) {
    beginTransaction();

    // The firstPerform flag will skip the first perform() since the position
    // was already changed by the user dragging on the canvas.
    performAction(new PositionChangeAction(graph, nodeId, oldX, oldY, newX, newY, postRestore),
                  undo_label::forPosition(graph, nodeId));
}
