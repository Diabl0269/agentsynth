#pragma once

// MacroFaceLayoutSource.h: a folded macro's face as the on-card editor's source. Every control goes by its item key
// (CardItemKey.h); every write goes through MacroGroupController::setMacroFace as one undo step, and only with a face
// MacroFaceValidator accepts. A faceless macro previews a suggested face until the first write.
// docs/macros/custom-module-design.md.

#include "MacroFaceSuggestion.h"
#include "MacroSet.h"
#include "Modules/ModCurve.h"
#include "OnCardLayoutSource.h"
#include "UI/Graph/CardLayoutEditor/OnCard/MacroBankSnapshot.h"
#include <tuple>

class AppUndoManager;
class GraphEditor;
class MacroControlModule;

namespace synth::ui {

class MacroFaceLayoutSource final : public OnCardLayoutSource {
public:
    MacroFaceLayoutSource(GraphEditor& editor, AppUndoManager* undo, juce::String macroId);
    ~MacroFaceLayoutSource() override;

    /** Shows the suggestion on a faceless macro; call once, before the editor opens over the card. */
    void showOpeningFace();

    /** The Add control list's last row: a new Macros knob put straight on the face. */
    static constexpr const char* kNewKnobKey = "+knob";

    bool isAlive() const override;
    juce::String title() const override;
    juce::String thisScopeText() const override { return "This macro"; }
    juce::String allScopeText() const override { return "This macro"; }
    juce::String resetText() const override { return "Reset to suggestion"; }
    juce::String resetTooltip() const override { return "Put the suggested controls back on the face"; }
    HiddenRows hiddenRows() const override { return HiddenRows::LeaveTheLayout; }
    bool supportsGroups() const override { return true; }
    std::vector<CardLayoutEditorParam> parameters() const override;
    CardLayout currentLayout() const override;
    void apply(const CardLayout& layout, bool allOfType) override;
    CardLayout reset(bool allOfType) override;
    bool hasPresets() const override { return false; }
    juce::StringArray listPresets() const override { return {}; }
    bool savePreset(const juce::String&, const CardLayout&) override { return false; }
    std::optional<CardLayout> loadPreset(const juce::String&) const override { return std::nullopt; }
    bool deletePreset(const juce::String&) override { return false; }

    juce::Component* findCard() const override;
    juce::uint32 glideKey() const override;
    int contentWidthFor(const CardLayout&) const override;
    void beginGroupedWrite() override;
    void endGroupedWrite() override;
    void restoreOpeningLayout() override;
    std::optional<OnCardMacroKnob> macroKnob(const juce::String& key) const override;
    bool setMacroKnob(const juce::String& key, const std::optional<juce::String>& name,
                      std::optional<bool> bipolar) override;
    bool offersScopes() const override { return false; }
    std::optional<std::vector<AddableControl>> ownAddableControls() const override;
    std::optional<CardLayout> layoutWithAdded(const juce::String& key) override;
    bool offersArrangements() const override;
    std::optional<FaceArrangement> arrangement() const override;
    CardLayout arrangedAs(FaceArrangement wanted) const override;
    bool offersHeader() const override { return true; }
    MacroFaceHeader header() const override;
    void setHeader(const MacroFaceHeader& header) override;
    bool headerKnobsAvailable() const override;
    bool headerWaveAvailable() const override;
    void pickColour(juce::Rectangle<int> screenArea) override;
    std::optional<juce::String> addOwnControl(const juce::String& key) override;
    juce::String moduleOf(const juce::String& key) const override;
    void sessionDone() override;
    void sessionEnded() override;
    void beforeResync() override;

private:
    const Macro* macro() const;
    std::set<juce::String> faceNodes() const; // the members a face may name now
    /** The face drawn now, without the items of members that have gone. */
    std::optional<MacroFace> shownFace() const;
    /** `layout` (keyed) as a face; nullopt when MacroFaceValidator refuses it. */
    std::optional<MacroFace> faceFrom(const CardLayout& layout) const;
    static CardLayout keyedLayout(CardLayout layout, double widthStep);
    bool write(const MacroFace& face);
    /** Runs `mutation` as one undo step over the graph and the macros (inside a grouped write: as part of it). */
    void recorded(const std::function<void()>& mutation);
    juce::String addNewKnob();
    /** A member Macros module as the session opened on it: what Cancel gives back. */
    MacroControlModule* bankOf(const juce::String& uuid) const;
    void rememberBanks();
    void restoreBanks();
    void restoreColour();

    juce::Component::SafePointer<juce::Component> editor_;
    GraphEditor* graphEditor() const;
    AppUndoManager* undo_;
    juce::String id_;
    bool openedFaceless_ = false;
    juce::Colour openingColour_;
    MacroFaceRef opening_;
    MacroFace suggestion_;
    std::vector<std::pair<juce::String, MacroBankSnapshot>> openingBanks_; // by member uuid
    std::vector<juce::String> addedBanks_; // the Macros modules "New knob" put in the macro
    int groupDepth_ = 0;
    juce::var graphBefore_, macrosBefore_;
};

} // namespace synth::ui
