#pragma once

#include "UI/Graph/CardLayoutEditor/OnCard/MacroBankSnapshot.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutSource.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

class AppUndoManager;
class GraphEditor;
class ModuleComponent;

namespace synth {
class ModuleCardLayoutStore;
}

namespace synth::ui {

/** The widgets that suit `param`, automatic first (the panel's Show as). */
std::vector<CardWidget> cardWidgetChoicesFor(const juce::RangedAudioParameter& param);

/**
 * A built-in module's card as the layout editor's source: its parameters are the ones its card body
 * shows, a write is the node's "cardLayout" property (or the type's default in the editor's bound
 * ModuleCardLayoutStore), and every write is its own undo step, recorded as it is made. Reaches the editor through a
 * SafePointer and the node by id, never the card, which every write rebuilds. Message thread only.
 * docs/layout/module-card-layout.md#editing-a-layout.
 */
class BuiltInCardLayoutSource final : public OnCardLayoutSource {
public:
    /** `undo` may be null (no undo step). The node must hold a card drawn from layout data. */
    BuiltInCardLayoutSource(GraphEditor& editor, ::AppUndoManager* undo, juce::AudioProcessorGraph::NodeID nodeId);
    ~BuiltInCardLayoutSource() override;

    bool isAlive() const override;
    juce::Component* findCard() const override;
    juce::uint32 glideKey() const override { return nodeId_.uid; }
    std::optional<OnCardMacroKnob> macroKnob(const juce::String& key) const override;
    /** The module's factory type name ("Filter"), the key of its per-type default and presets. */
    juce::String moduleType() const override { return moduleType_; }
    juce::String title() const override;
    juce::String thisScopeText() const override { return "This module"; }
    juce::String allScopeText() const override;
    juce::String resetText() const override { return "Reset to default"; }
    juce::String resetTooltip() const override;
    HiddenRows hiddenRows() const override { return HiddenRows::StayInPlace; }
    bool supportsGroups() const override { return true; }

    std::vector<CardLayoutEditorParam> parameters() const override;
    CardLayout currentLayout() const override;
    /** The width `layout`'s content would need on this card (px), before any width step; what the step is fitted to. */
    int contentWidthFor(const CardLayout& layout) const override;
    /** The width the card is left at by a write that makes its lanes need `lanesWidth`: its content's width, at the
     *  step that write fits (cardwidth::stepAfterEdit). What a lane drop's preview draws, so it is the commit. */
    int fittedWidthForLanes(int lanesWidth) const override;
    void apply(const CardLayout& layout, bool allOfType) override;
    CardLayout reset(bool allOfType) override;
    /** Writes back the node's override as it stood when this source was made (or clears it, when it had
     *  none), puts back the type's default if an Apply to all or Reset changed it, and rebuilds the card:
     *  a cancelled session leaves the layout as it opened. On a Macros card, knob names, polarity and curves go back
     *  too. Recorded as one more undo step (when it
     *  changes anything), so undo brings the cancelled edits back. */
    void restoreOpeningLayout() override;

    /** The Macros card: sets knob `paramId`'s name and/or polarity (the module's own state, not the layout's) as ONE
     *  undo step, and puts the new name on the card's caption. False when the node is not a Macros bank. */
    bool setMacroKnob(const juce::String& paramId, const std::optional<juce::String>& name,
                      std::optional<bool> bipolar) override;

    /** Writes made between these two calls (a write, then the repack the write called for) are recorded as ONE
     *  undo step, from the graph as it was at the begin. Calls nest; only the outermost end records. */
    void beginGroupedWrite() override;
    void endGroupedWrite() override;

    bool hasPresets() const override { return store() != nullptr || !builtInPresets().empty(); }
    juce::StringArray listPresets() const override;
    bool savePreset(const juce::String& name, const CardLayout& layout) override;
    std::optional<CardLayout> loadPreset(const juce::String& name) const override;
    bool deletePreset(const juce::String& name) override;

private:
    /** The code presets of this module type (empty for most types). */
    const std::vector<std::pair<juce::String, CardLayout>>& builtInPresets() const;
    bool isBuiltInPreset(const juce::String& name) const;
    juce::AudioProcessor* module() const;
    ModuleComponent* card() const;
    ModuleCardLayoutStore* store() const;
    juce::AudioProcessorGraph* graph() const;
    void refreshCard();
    /** The graph as it is now when undo is on (the "before" of a write), else void. */
    juce::var snapshotBeforeWrite() const;
    /** Records the difference from `before` to the graph now as one undo step; none when nothing changed. */
    void recordSince(const juce::var& before);

    juce::Component::SafePointer<juce::Component> editor_;
    ::AppUndoManager* undo_;
    juce::AudioProcessorGraph::NodeID nodeId_;
    juce::AudioProcessor* openedOn_ = nullptr; ///< Identity only, never dereferenced unless the node still holds it.
    juce::String moduleType_;
    juce::var openingOverride_;                    ///< The node's "cardLayout" JSON at construction; void = none.
    std::optional<CardLayout> openingDefault_;     ///< The type's stored default at construction; none = no file.
    int groupDepth_ = 0;                           ///< Open beginGroupedWrite calls; a write records nothing while > 0.
    juce::var groupBefore_;                        ///< The graph at the outermost begin.
    bool defaultTouched_ = false;                  ///< An Apply to all or Reset wrote or cleared the type's default.
    std::optional<MacroBankSnapshot> openingBank_; ///< A Macros module's own state at construction.
};

} // namespace synth::ui
