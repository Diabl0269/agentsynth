// PickerColourSurfacesGraph.cpp -- picker users on the graph canvas: a macro open and collapsed, a macro port (its
// jack, docked and on the card, and the swatch in the Configure I/O dialog) and a track that owns its channel macro.
#include "../../Macros/MacroPortWidgetTestHelpers.h"
#include "../../Mixer/ChannelFlow/ChannelFlowTestRigs.h"
#include "PickerColourSurfaces.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/MacroGroupController/MacroColourGlide.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Timeline/TrackChannelLinkController.h"

namespace picker_colour_test {

namespace {

Shown macroShown(GraphEditor& editor, const juce::String& macroId) {
    return {"macro",
            [&editor, macroId] {
                return editor.getMacroController().drawnMacroColour(macroId, editor.getMacros().find(macroId)->colour);
            },
            [&editor](double ms) { editor.getMacroController().getColourGlide()->glide().stepForTest(ms); }};
}

class MacroColour : public PickerUser {
public:
    explicit MacroColour(bool collapsed) {
        undo_.setGraphEditor(&editor_);
        editor_.setSize(1600, 1200);
        macroId_ = makeTwoMemberMacro(editor_, engine_);
        editor_.getMacroController().setMacroCollapsed(macroId_, collapsed);
        editor_.updateComponents();
    }
    std::unique_ptr<juce::Component> openPicker() override { return editor_.createMacroColourPickerForTest(macroId_); }
    std::vector<Shown> shown() override { return {macroShown(editor_, macroId_)}; }

private:
    OffScreenEases offScreen_;
    AudioEngine engine_;
    AppUndoManager undo_;
    GraphEditor editor_{engine_, &undo_};
    juce::String macroId_;
};

/** A port's colour from the Configure I/O dialog, wired as the editor wires it. */
class MacroPortColour : public PickerUser {
public:
    explicit MacroPortColour(bool collapsed)
        : collapsed_(collapsed) {
        undo_.setGraphEditor(&editor_);
        editor_.setSize(1600, 1200);
        auto& macros = editor_.getMacroController();
        macroId_ = makeTwoMemberMacro(editor_, engine_);
        macros.setMacroCollapsed(macroId_, false);
        port_ = macros.addMacroPort(macroId_, true, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1, "In");
        macros.setMacroCollapsed(macroId_, collapsed);
        editor_.updateComponents();
        dialog_ = std::make_unique<synth::ui::MacroPortConfigDialog>(
            juce::String("Macro"),
            std::vector<synth::ui::MacroPortConfigDialog::PortRow>{
                {port_, true, "In", synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1, std::nullopt}});
        dialog_->onPreviewPortColour = [this](const juce::String& u, juce::Colour c) {
            editor_.previewMacroPortColour(macroId_, u, c);
        };
        dialog_->onChangePortColour = [this](const juce::String& u, std::optional<juce::Colour> c) {
            editor_.changeMacroPortColour(macroId_, u, c);
        };
    }
    std::unique_ptr<juce::Component> openPicker() override { return dialog_->createRowColourPickerForTest(0); }
    std::vector<Shown> shown() override {
        const auto step = [this](double ms) { editor_.getMacroController().getColourGlide()->glide().stepForTest(ms); };
        const Shown swatch{"dialog swatch", [this] { return dialog_->getRowDisplayColourForTest(0); },
                           [this](double ms) { dialog_->stepRowColourGlideForTest(0, ms); }};
        if (collapsed_)
            return {{"card jack",
                     [this] {
                         return editor_.getMacroController().getMacroCardForTest(macroId_)->resolvePortJackColour(
                             port_, port()->colour, tint());
                     },
                     step},
                    swatch};
        return {{"docked jack",
                 [this] {
                     // As its paint does: the previewed or stored colour, through the canvas's ease.
                     const auto resting = findComponent(editor_, nodeIdForUuid(engine_, port_))
                                              ->effectiveMacroPortJackColour(port(), tint());
                     return editor_.getMacroController().drawnPortColour(macroId_, port_, resting);
                 },
                 step},
                swatch};
    }

private:
    const synth::MacroPort* port() {
        return editor_.getMacroController().macroPortOwnerFor(nodeIdForUuid(engine_, port_)).port;
    }
    juce::Colour tint() { return synth::theme::themeOf(editor_).colors.accent; }

    OffScreenEases offScreen_;
    bool collapsed_;
    AudioEngine engine_;
    AppUndoManager undo_;
    GraphEditor editor_{engine_, &undo_};
    juce::String macroId_, port_;
    std::unique_ptr<synth::ui::MacroPortConfigDialog> dialog_;
};

/** A track that owns its channel macro: the track's picker recolours both. */
class LinkedMacro : public PickerUser {
public:
    LinkedMacro() {
        constexpr int midi = juce::AudioProcessorGraph::midiChannelIndex;
        auto& graph = patch_.engine.getGraph();
        juce::String inUuid, oscUuid, stripUuid;
        auto* trackIn = addPlainNodeCFT(graph, "Track In", {0, 0}, inUuid);
        auto* osc = addPlainNodeCFT(graph, "Oscillator", {200, 0}, oscUuid);
        auto* strip = addPlainNodeCFT(graph, "Channel Strip", {400, 0}, stripUuid);
        graph.addConnection({{trackIn->nodeID, midi}, {osc->nodeID, midi}});
        const int oscRight = dynamic_cast<ModuleBase*>(osc->getProcessor())->rightAudioLegChannel();
        graph.addConnection({{osc->nodeID, 0}, {strip->nodeID, 0}});
        graph.addConnection({{osc->nodeID, oscRight}, {strip->nodeID, ChannelStripModule::kRightBase}});
        graph.addConnection({{strip->nodeID, 0}, {patch_.output->nodeID, 0}});
        graph.addConnection({{strip->nodeID, ChannelStripModule::kRightBase}, {patch_.output->nodeID, 1}});
        track_ = doc_.addTrack(synth::TrackKind::Midi, "Lead");
        doc_.setTrackBinding(track_, inUuid);
        macroId_ = editor_.getMacroController().addMacroForMembers({inUuid, oscUuid, stripUuid}, "Lead", {0, 0});
        editor_.setSize(1600, 1200);
        editor_.getMacroController().setMacroCollapsed(macroId_, true);
        editor_.updateComponents();
        link_.reconcileLinkedTracks(); // the macro wears its track's colour
        shown().front().step(1000.0);
    }
    std::unique_ptr<juce::Component> openPicker() override {
        return link_.buildOwnedMacroColourPicker(track_, nullptr);
    }
    std::vector<Shown> shown() override { return {macroShown(editor_, macroId_)}; }

private:
    OffScreenEases offScreen_;
    HostedPatchCFT patch_;
    AppUndoManager undo_;
    synth::TimelineDoc doc_;
    GraphEditor editor_{patch_.engine, &undo_};
    synth::ui::TrackChannelLinkController link_{patch_.engine, doc_, undo_, editor_};
    synth::TrackId track_;
    juce::String macroId_;
};

} // namespace

void appendGraphUsers(std::vector<Entry>& list) {
    list.push_back({"Open macro", [] { return std::make_unique<MacroColour>(false); }});
    list.push_back({"Collapsed macro", [] { return std::make_unique<MacroColour>(true); }});
    list.push_back({"Macro port, docked", [] { return std::make_unique<MacroPortColour>(false); }});
    list.push_back({"Macro port, on the card", [] { return std::make_unique<MacroPortColour>(true); }});
    list.push_back({"Track with its channel macro", [] { return std::make_unique<LinkedMacro>(); }});
}

} // namespace picker_colour_test

// The docked jack's own paint, not only the colour it asks for: a frame on the way is neither the old picture nor the
// new.
TEST(PickerColourSurfaces, ADockedPortPaintsTheColourOnItsWay) {
    const picker_colour_test::OffScreenEases offScreen;
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    synth::ui::setReducedMotionForTest(false);
    {
        AudioEngine engine;
        AppUndoManager undo;
        GraphEditor editor(engine, &undo);
        undo.setGraphEditor(&editor);
        editor.setSize(1600, 1200);
        const auto macroId = makeTwoMemberMacro(editor, engine);
        auto& macros = editor.getMacroController();
        macros.setMacroCollapsed(macroId, false);
        const auto port =
            macros.addMacroPort(macroId, true, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1, "In");
        editor.updateComponents();
        auto* widget = findComponent(editor, nodeIdForUuid(engine, port));
        ASSERT_NE(widget, nullptr);
        const auto picture = [widget] {
            juce::Image image(juce::Image::ARGB, widget->getWidth(), widget->getHeight(), true,
                              juce::SoftwareImageType());
            juce::Graphics g(image);
            widget->paintEntireComponent(g, false);
            return image;
        };
        const auto same = [](const juce::Image& a, const juce::Image& b) {
            for (int y = 0; y < a.getHeight(); ++y)
                for (int x = 0; x < a.getWidth(); ++x)
                    if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                        return false;
            return true;
        };
        const auto before = picture();
        {
            const synth::ui::ColourPick pick(synth::ui::ColourPick::Kind::Pick);
            editor.previewMacroPortColour(macroId, port, juce::Colour(0xff20e040));
        }
        auto& glide = macros.getColourGlide()->glide();
        glide.stepForTest(40.0);
        const auto mid = picture();
        glide.stepForTest(1000.0);
        const auto after = picture();
        EXPECT_FALSE(same(before, after)) << "the jack changed colour";
        EXPECT_FALSE(same(mid, before)) << "it has left the old colour";
        EXPECT_FALSE(same(mid, after)) << "it has not jumped to the new one";
    }
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    synth::ui::setReducedMotionForTest(std::nullopt);
}
