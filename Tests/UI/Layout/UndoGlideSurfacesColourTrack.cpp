// UndoGlideSurfacesColourTrack.cpp -- the registry fixtures for a track's colour changed through the colour picker's
// commit (one undo step) and undone: the timeline header's stripe, the clips in the clip lane, the mixer strip's dot,
// the automation lane's stripe and the modulator row's tag. Every surface that shows the colour glides in step, each on
// its own tween. drawn() is the red channel (0..255) of the colour as drawn; the two colours differ in red by
// construction (docs/layout/undo-glide.md).
//
// Below the registry: every surface that colours a track by its drawn-muted state (DrawnMuted.h) fades on a forward
// mute edit and back on its undo, for every cause: the track's own M, its folder's M, the clip's own mute and a solo on
// another track. Each (surface, cause) runs in a fresh app: settle, edit, one mid-frame strictly between the two
// resting looks, the muted resting look, then undo with its own mid-frame and the first look back. A surface that
// switched in one frame (the colour-only one-frame pop) fails the mid-frame check
// (docs/timeline/tracks.md#muted-looks).
#include "../../Macros/MacroPortWidgetTestHelpers.h"
#include "../../Mixer/ChannelFlow/ChannelFlowTestRigs.h"
#include "../../TestWait.h"
#include "../Timeline/AutomationLanes/AutomationLanesModulatorHost.h"
#include "../Timeline/TimelinePanel/TimelinePanelTestFixture.h"
#include "AppUndoManager.h"
#include "BottomDockActiveTabResetGuard.h"
#include "FadeVisibilityTestGuard.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "PickerColourSurfaces.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Graph/MacroGroupController/MacroColourGlide.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerZonesPane/MixerZonesRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipColourGlide.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackChannelLinkController.h"
#include "UI/Timeline/TrackColour.h"
#include "UI/Timeline/TrackColourPicker.h"
#include "UndoGlideSliderSurface.h"
#include "UndoGlideSurfaces.h"
#include <gtest/gtest.h>

namespace undo_glide_test {

namespace {

using synth::ui::RestoredColourGlide;

/** A colour whose red is far from `was`'s. */
juce::Colour farFrom(juce::Colour was) { return juce::Colour::fromRGB(was.getRed() < 128 ? 255 : 0, 90, 200); }

/** Every fixture lets glides run as if their owners were on screen for as long as it lives. */
struct OffScreenGlides {
    OffScreenGlides() { RestoredColourGlide::setAnimateOffScreenForTest(true); }
    ~OffScreenGlides() { RestoredColourGlide::setAnimateOffScreenForTest(false); }
};

/** The colour picker's commit for one track (the function the swatch click runs), then one undo step. */
void commitTrackColour(synth::TimelineDoc& doc, AppUndoManager& undo, synth::TrackId track, juce::Colour to) {
    synth::ui::TrackColourPickerContext context;
    context.doc = &doc;
    context.targets = {track};
    context.performEdit = [&](const std::function<void()>& edit) { undo.recordTimelineChange(doc, edit); };
    auto picker = synth::ui::buildTrackColourPicker(context, track);
    picker->setCurrentColourForTest(to);
    picker->commitForTest();
}

enum class Shows { header, clips, mixer, mixerRow };

/** A MIDI track with a clip, in the app's timeline panel and mixer; the track's colour committed through the picker. */
class TrackColourSurface : public Surface {
public:
    explicit TrackColourSurface(Shows shows)
        : shows_(shows) {
        mc_.setSize(1400, 900);
        if (inMixer()) {
            mc_.getAudioEngine().suspendDeviceCallback();
            mc_.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
        }
        mc_.newPatchForTest();
        if (inMixer())
            mc_.simulateAddAudioTrackClick(); // a channel strip with its own column
        else
            mc_.simulateAddMidiTrackClick();
        panel().setSize(1400, 700);
        track_ = doc().getTracks().front().id;
        if (shows_ == Shows::clips)
            clip_ = doc().addClip(track_, 0.0, 4.0, "Clip");
        if (inMixer()) {
            for (int i = 0; i < 3; ++i)
                synth::test::flushMessageQueue();
            auto& mixer = mc_.getBottomDock().getMixerPanel();
            mixer.setSize(1400, 300);
            mixer.rebuild();
            mixer.resized();
        }
    }

    void move() override {
        commitTrackColour(doc(), mc_.getUndoManager(), track_, farFrom(resting()));
        settle();
    }
    bool undo() override { return mc_.getUndoManager().undo(); }
    bool redo() override { return mc_.getUndoManager().redo(); }
    double drawn() const override { return drawnColour().getRed(); }
    bool gliding() const override { return glide().isGliding(); }
    void stepTo(double elapsedMs) override { glide().stepForTest(elapsedMs); }
    juce::Component* paintedComponent() override {
        switch (shows_) {
        case Shows::header:
            return header();
        case Shows::clips:
            return &panel().getClipLaneArea();
        case Shows::mixer:
            return column() != nullptr ? &column()->getHeaderForTest() : nullptr;
        case Shows::mixerRow:
            return &row();
        }
        return nullptr;
    }

private:
    bool inMixer() const noexcept { return shows_ == Shows::mixer || shows_ == Shows::mixerRow; }
    synth::ui::MixerZonesRow& row() const {
        return *mc_.getBottomDock().getMixerPanel().getZonesPaneForTest().getRowForTest(0);
    }
    synth::TimelineDoc& doc() { return mc_.getTimelineDoc(); }
    const synth::Track& track() const { return *mc_.getTimelineDoc().getTrack(track_); }
    synth::ui::TimelinePanelComponent& panel() { return mc_.getTimelinePanel(); }
    synth::ui::TimelineTrackHeaderComponent* header() const {
        for (int i = 0; i < mc_.getTimelinePanel().getTrackHeaderCount(); ++i)
            if (mc_.getTimelinePanel().getTrackHeaderAt(i)->getTrackId() == track_)
                return mc_.getTimelinePanel().getTrackHeaderAt(i);
        return nullptr;
    }
    synth::ui::MixerColumnComponent* column() const {
        return mc_.getBottomDock().getMixerPanel().getStripColumnForTest(0);
    }
    juce::Colour resting() const { return synth::ui::resolveTrackColour(track().colourArgb, 0, false); }

    RestoredColourGlide& glide() const {
        switch (shows_) {
        case Shows::header:
            return header()->colourGlide();
        case Shows::clips:
            return mc_.getTimelinePanel().getClipLaneArea().getColourGlideForTest().glide;
        case Shows::mixerRow:
            return row().colourGlide();
        default:
            return column()->headerColourGlide();
        }
    }
    juce::Colour drawnColour() const {
        switch (shows_) {
        case Shows::header:
            return header()->getDrawnColour();
        case Shows::clips:
            return glide().drawn(clip_.value, resting());
        case Shows::mixerRow:
            return row().getDrawnColour();
        default:
            return column()->getDrawnHeaderColour();
        }
    }
    void settle() { glide().stepForTest(1000.0); }

    OffScreenGlides offScreen_;
    BottomDockActiveTabResetGuardMDT resetGuard_;
    mutable MainComponent mc_{std::make_unique<MockProviderTL>()};
    Shows shows_;
    synth::TrackId track_;
    synth::ClipId clip_;
};

enum class Lane { header, modulatorRow };

/** An automation lane (with an LFO routing) under a Bass track: its header's stripe and the modulator row's tag. */
class LaneColourSurface : public Surface {
public:
    explicit LaneColourSurface(Lane lane)
        : lane_(lane) {
        h_.host.modulators.push_back(modulator_rows_test::lfoInfo("1"));
        bass_ = doc().addTrack(synth::TrackKind::Midi, "Bass");
        cutoff_ = h_.f.addLane(bass_, "cutoff");
        h_.f.panel.setTrackAutomationExpanded(bass_, true);
        glide().stepForTest(1000.0);
    }

    void move() override {
        commitTrackColour(doc(), h_.f.undo, bass_, farFrom(resting()));
        glide().stepForTest(1000.0);
    }
    bool undo() override { return h_.f.undo.undo(); }
    bool redo() override { return h_.f.undo.redo(); }
    double drawn() const override {
        const auto rest = resting();
        return (lane_ == Lane::header ? header()->colourGlide() : row()->colourGlide()).drawn(0, rest).getRed();
    }
    bool gliding() const override { return glide().isGliding(); }
    void stepTo(double elapsedMs) override { glide().stepForTest(elapsedMs); }
    juce::Component* paintedComponent() override {
        return lane_ == Lane::header ? static_cast<juce::Component*>(header()) : row();
    }

private:
    synth::TimelineDoc& doc() { return h_.f.doc; }
    juce::Colour resting() const {
        const auto* t = h_.f.doc.getTrack(bass_);
        return synth::ui::resolveTrackColour(t->colourArgb, 0, false);
    }
    synth::ui::AutomationLaneHeaderComponent* header() const { return h_.f.panel.laneHeaderForTest(cutoff_); }
    synth::ui::ModulatorRow* row() const { return h_.f.panel.getAutomationLanes().modulatorRowFor(cutoff_, 0); }
    RestoredColourGlide& glide() const {
        return lane_ == Lane::header ? header()->colourGlide() : row()->colourGlide();
    }

    OffScreenGlides offScreen_;
    mutable modulator_rows_test::HostedLanes h_;
    Lane lane_;
    synth::TrackId bass_;
    synth::LaneId cutoff_;
};

} // namespace

void appendTrackColourEntries(std::vector<Entry>& list) {
    list.push_back(
        {"Track colour (timeline header)", false, [] { return std::make_unique<TrackColourSurface>(Shows::header); }});
    list.push_back({"Track colour (clips)", false, [] { return std::make_unique<TrackColourSurface>(Shows::clips); }});
    list.push_back(
        {"Track colour (mixer strip)", false, [] { return std::make_unique<TrackColourSurface>(Shows::mixer); }});
    list.push_back({"Track colour (mixer channel list)", false,
                    [] { return std::make_unique<TrackColourSurface>(Shows::mixerRow); }});
    list.push_back(
        {"Automation lane colour (header)", false, [] { return std::make_unique<LaneColourSurface>(Lane::header); }});
    list.push_back(
        {"Modulator row colour", false, [] { return std::make_unique<LaneColourSurface>(Lane::modulatorRow); }});
}

namespace {

/** Also here, with the other fixtures of a real mixer column: a bus strip's column with one send, for the slider
 *  glides of its pan and its send level. */
class MixerColumnSliderSurface : public SliderSurface {
public:
    explicit MixerColumnSliderSurface(bool send)
        : send_(send) {
        engine_.getGraph().setPlayConfigDetails(0, 2, 44100.0, 512);
        editor_.setSize(900, 600);
        undo_.setGraphEditor(&editor_);
        const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
        const auto channel = synth::buildBusChannel(engine_.getGraph(), layout);
        synth::MixerColumn model;
        for (const auto& candidate : synth::buildMixerSnapshot(engine_.getGraph(), doc_, editor_.getMacros()).columns)
            if (candidate.nodeId == channel.strip->nodeID)
                model = candidate;
        synth::MixerSendEntry entry;
        entry.slot = 0;
        entry.targetName = "Bus";
        model.sends.push_back(entry);
        editor_.updateComponents(); // the cards record a parameter's gesture as one undo step, as in the app
        column_.configure(engine_.getGraph(), undo_, editor_.getMacros(), editor_, engine_);
        column_.setSize(140, 700);
        column_.setColumn(model, "");
    }
    bool undo() override { return undo_.undo(); }
    bool redo() override { return undo_.redo(); }
    void move() override { drag(-60); }
    juce::String readout() const override {
        auto& column = const_cast<synth::ui::MixerColumnComponent&>(column_);
        return send_ ? juce::String() : column.getPanValueTextForTest().getText();
    }

private:
    juce::Slider& slider() const override {
        auto& column = const_cast<synth::ui::MixerColumnComponent&>(column_);
        return send_ ? *column.getSendListForTest().getKnobForTest(0) : column.getPanSliderForTest();
    }

    const bool send_;
    ForceSliderGlides forced_;
    AudioEngine engine_{AudioEngine::HostMode::Hosted};
    AppUndoManager undo_;
    GraphEditor editor_{engine_, &undo_};
    synth::TimelineDoc doc_;
    synth::ui::MixerColumnComponent column_;
};

} // namespace

std::unique_ptr<SliderSurface> makeMixerPan() { return std::make_unique<MixerColumnSliderSurface>(false); }
std::unique_ptr<SliderSurface> makeMixerSendLevel() { return std::make_unique<MixerColumnSliderSurface>(true); }

} // namespace undo_glide_test

// The colour picker's users that need the whole app: tracks, one and several, and a mixer strip in its macro's colour.
namespace picker_colour_test {

namespace {

/** Two audio tracks of different colours, each with a clip, in the app's timeline and mixer. */
class AppTracks : public PickerUser {
public:
    explicit AppTracks(int selected) {
        mc_.setSize(1400, 900);
        mc_.getAudioEngine().suspendDeviceCallback();
        mixer().setVisible(true); // a hidden mixer defers its rebuilds
        mc_.newPatchForTest();
        mc_.simulateAddAudioTrackClick();
        mc_.simulateAddAudioTrackClick();
        panel().setSize(1400, 700);
        const juce::uint32 colours[] = {0xff209050, 0xffd04060};
        for (int i = 0; i < 2; ++i) {
            tracks_.push_back(doc().getTracks()[(size_t)i].id);
            clips_.push_back(doc().addClip(tracks_.back(), 0.0, 4.0, "Clip"));
            doc().setTrackColour(tracks_.back(), colours[i]);
        }
        picked_ = {tracks_.begin(), tracks_.begin() + selected};
        panel().selectTracks(picked_, picked_.front());
        refresh();
        mixer().setSize(1400, 300);
        mixer().rebuild();
        mixer().resized();
        refresh();
        for (const auto& place : shown())
            place.step(1000.0);
    }

    std::unique_ptr<juce::Component> openPicker() override {
        return header(picked_.front())->createColourPickerForTest();
    }
    void refresh() override {
        for (int i = 0; i < 3; ++i)
            synth::test::flushMessageQueue();
    }
    std::vector<Shown> shown() override {
        std::vector<Shown> out;
        for (size_t i = 0; i < picked_.size(); ++i) {
            const auto id = tracks_[i];
            const auto n = " " + std::to_string(i + 1);
            out.push_back({"header" + n, [this, id] { return header(id)->getDrawnColour(); },
                           [this, id](double ms) { header(id)->colourGlide().stepForTest(ms); }});
            out.push_back({"clip" + n,
                           [this, id, i] {
                               return clipArea().drawnClipColour(*doc().getTrack(id), (int)i,
                                                                 *doc().getClip(clips_[i]));
                           },
                           [this](double ms) { clipArea().getColourGlideForTest().glide.stepForTest(ms); }});
            out.push_back(
                {"mixer strip" + n, [this, i] { return mixer().getStripColumnForTest((int)i)->getDrawnHeaderColour(); },
                 [this, i](double ms) { mixer().getStripColumnForTest((int)i)->headerColourGlide().stepForTest(ms); }});
            out.push_back({"mixer channel list" + n, [this, i] { return listRow((int)i).getDrawnColour(); },
                           [this, i](double ms) { listRow((int)i).colourGlide().stepForTest(ms); }});
        }
        return out;
    }

private:
    synth::TimelineDoc& doc() { return mc_.getTimelineDoc(); }
    synth::ui::TimelinePanelComponent& panel() { return mc_.getTimelinePanel(); }
    synth::ui::TimelineClipLaneArea& clipArea() { return panel().getClipLaneArea(); }
    synth::ui::MixerZonesRow& listRow(int i) { return *mixer().getZonesPaneForTest().getRowForTest(i); }
    synth::ui::MixerPanelComponent& mixer() { return mc_.getBottomDock().getMixerPanel(); }
    synth::ui::TimelineTrackHeaderComponent* header(synth::TrackId id) {
        for (int i = 0; i < panel().getTrackHeaderCount(); ++i)
            if (panel().getTrackHeaderAt(i)->getTrackId() == id)
                return panel().getTrackHeaderAt(i);
        return nullptr;
    }

    OffScreenEases offScreen_;
    BottomDockActiveTabResetGuardMDT resetGuard_;
    MainComponent mc_{std::make_unique<MockProviderTL>()};
    std::vector<synth::TrackId> tracks_, picked_;
    std::vector<synth::ClipId> clips_;
};

/** A channel fed by no track: the strip shows its macro's colour, picked from the macro. */
class MacroStrip : public PickerUser {
public:
    MacroStrip() {
        mc_.setSize(1400, 900);
        mc_.getAudioEngine().suspendDeviceCallback();
        mixer().setVisible(true);
        mc_.newPatchForTest();
        mc_.simulateAddAudioTrackClick();
        refresh();
        macroId_ = mc_.getGraphEditor().getMacros().getAll().front().id;
        mc_.getTimelineDoc().removeTrack(mc_.getTimelineDoc().getTracks().front().id);
        refresh();
        mixer().setSize(1400, 300);
        mixer().rebuild();
        mixer().resized();
        refresh();
        for (const auto& place : shown())
            place.step(1000.0);
    }
    std::unique_ptr<juce::Component> openPicker() override {
        return mc_.getGraphEditor().createMacroColourPickerForTest(macroId_);
    }
    void refresh() override {
        for (int i = 0; i < 3; ++i)
            synth::test::flushMessageQueue();
    }
    std::vector<Shown> shown() override {
        return {{"mixer strip", [this] { return mixer().getStripColumnForTest(0)->getDrawnHeaderColour(); },
                 [this](double ms) { mixer().getStripColumnForTest(0)->headerColourGlide().stepForTest(ms); }},
                {"mixer channel list", [this] { return listRow().getDrawnColour(); },
                 [this](double ms) { listRow().colourGlide().stepForTest(ms); }}};
    }

private:
    synth::ui::MixerPanelComponent& mixer() { return mc_.getBottomDock().getMixerPanel(); }
    synth::ui::MixerZonesRow& listRow() { return *mixer().getZonesPaneForTest().getRowForTest(0); }

    OffScreenEases offScreen_;
    BottomDockActiveTabResetGuardMDT resetGuard_;
    MainComponent mc_{std::make_unique<MockProviderTL>()};
    juce::String macroId_;
};

} // namespace

void appendAppUsers(std::vector<Entry>& list) {
    list.push_back({"One track", [] { return std::make_unique<AppTracks>(1); }});
    list.push_back({"Several tracks", [] { return std::make_unique<AppTracks>(2); }});
    list.push_back({"Macro on a mixer strip", [] { return std::make_unique<MacroStrip>(); }});
}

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

namespace mute_glide_test {

namespace {

using synth::ui::ButtonStateEase;
using synth::ui::RestoredColourGlide;

enum class Surface { headerSwatch, clips, mixerStrip, laneHeader, muteButton };
enum class Cause { own, folder, clip, soloElsewhere };

const char* nameOf(Surface s) {
    switch (s) {
    case Surface::headerSwatch:
        return "track header swatch";
    case Surface::clips:
        return "clips";
    case Surface::mixerStrip:
        return "mixer strip colour";
    case Surface::laneHeader:
        return "automation lane stripe";
    case Surface::muteButton:
        return "M button";
    }
    return "";
}

const char* nameOf(Cause c) {
    switch (c) {
    case Cause::own:
        return "own M";
    case Cause::folder:
        return "folder M";
    case Cause::clip:
        return "clip mute";
    case Cause::soloElsewhere:
        return "solo elsewhere";
    }
    return "";
}

struct OffScreenGlides {
    OffScreenGlides() { RestoredColourGlide::setAnimateOffScreenForTest(true); }
    ~OffScreenGlides() { RestoredColourGlide::setAnimateOffScreenForTest(false); }
};

/** Two audio tracks, A (with a clip and an automation lane) and B; A optionally in a folder. Mixer shown. */
class MuteRig {
public:
    ~MuteRig() { mc_.setLookAndFeel(nullptr); }
    explicit MuteRig(bool inFolder) {
        mc_.setLookAndFeel(&lookAndFeel_);
        mc_.setSize(1400, 900);
        mc_.getAudioEngine().suspendDeviceCallback();
        mc_.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
        mc_.newPatchForTest();
        mc_.simulateAddAudioTrackClick();
        mc_.simulateAddAudioTrackClick();
        panel().setSize(1400, 700);
        a_ = doc().getTracks()[0].id;
        b_ = doc().getTracks()[1].id;
        clip_ = doc().addClip(a_, 0.0, 4.0, "Clip");
        lane_ = doc().addLane(a_, "lane-node", "gain", {});
        panel().setTrackAutomationExpanded(a_, true);
        if (inFolder) {
            panel().selectTracks({a_}, a_);
            panel().keyPressed(juce::KeyPress('g', juce::ModifierKeys::commandModifier, 0));
            for (const auto& t : doc().getTracks())
                if (t.kind == synth::TrackKind::Folder)
                    folder_ = t.id;
        }
        settle();
        auto& mixer = mc_.getBottomDock().getMixerPanel();
        mixer.setSize(1400, 300);
        mixer.rebuild();
        mixer.resized();
        settle();
    }

    void apply(Cause cause) {
        switch (cause) {
        case Cause::own:
            header(a_)->getMuteButton().onClick();
            break;
        case Cause::folder:
            header(folder_)->getMuteButton().onClick();
            break;
        case Cause::clip:
            mc_.getUndoManager().recordTimelineChange(doc(), [&] { doc().setClipMuted(clip_, true); });
            break;
        case Cause::soloElsewhere:
            header(b_)->getSoloButton().onClick();
            break;
        }
        flush();
    }
    bool undo() {
        const bool done = mc_.getUndoManager().undo();
        flush();
        return done;
    }

    /** How far the surface is drawn toward muted, as one number that differs between the two resting looks. */
    double drawn(Surface s) {
        switch (s) {
        case Surface::headerSwatch:
            return header(a_)->getDrawnColour().getAlpha();
        case Surface::clips:
            return panel()
                .getClipLaneArea()
                .drawnClipColour(*doc().getTrack(a_), indexOf(a_), *doc().getClip(clip_))
                .getAlpha();
        case Surface::mixerStrip:
            return column() != nullptr ? column()->getDrawnHeaderColour().getAlpha() : -1.0;
        case Surface::laneHeader: {
            auto* lane = panel().laneHeaderForTest(lane_);
            return lane != nullptr ? lane->getDrawnColour().getAlpha() : -1.0;
        }
        case Surface::muteButton: {
            auto& m = header(a_)->getMuteButton();
            paintOnce(m); // the ease retargets at paint
            const auto amounts = ButtonStateEase::current(m);
            return amounts.on + amounts.ring;
        }
        }
        return -1.0;
    }

    /** One display frame of every fade in flight, a third of the way. */
    void stepMid() {
        for (auto* g : glides())
            g->stepForTest(50.0);
        ButtonStateEase::stepAllForTest(0.4f);
    }
    void settle() {
        flush();
        for (auto* g : glides())
            g->stepForTest(1000.0);
        ButtonStateEase::stepAllForTest(1.0f);
    }

private:
    synth::TimelineDoc& doc() { return mc_.getTimelineDoc(); }
    synth::ui::TimelinePanelComponent& panel() { return mc_.getTimelinePanel(); }
    int indexOf(synth::TrackId id) {
        const auto& tracks = doc().getTracks();
        for (int i = 0; i < (int)tracks.size(); ++i)
            if (tracks[(size_t)i].id == id)
                return i;
        return -1;
    }
    synth::ui::TimelineTrackHeaderComponent* header(synth::TrackId id) {
        for (int i = 0; i < panel().getTrackHeaderCount(); ++i)
            if (panel().getTrackHeaderAt(i)->getTrackId() == id)
                return panel().getTrackHeaderAt(i);
        return nullptr;
    }
    synth::ui::MixerColumnComponent* column() { return mc_.getBottomDock().getMixerPanel().getStripColumnForTest(0); }
    std::vector<RestoredColourGlide*> glides() {
        std::vector<RestoredColourGlide*> out;
        if (auto* h = header(a_))
            out.push_back(&h->colourGlide());
        out.push_back(&panel().getClipLaneArea().getColourGlideForTest().glide);
        if (auto* c = column())
            out.push_back(&c->headerColourGlide());
        if (auto* lane = panel().laneHeaderForTest(lane_))
            out.push_back(&lane->colourGlide());
        return out;
    }
    static void paintOnce(juce::Component& c) {
        if (c.getWidth() <= 0 || c.getHeight() <= 0)
            c.setSize(24, 20);
        juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        c.paintEntireComponent(g, false);
    }
    static void flush() {
        for (int i = 0; i < 3; ++i)
            synth::test::flushMessageQueue();
    }

    OffScreenGlides offScreen_;
    FadeAnimateGuard buttonEases_;             // the M's fill and ring ease as on screen
    synth::theme::AppLookAndFeel lookAndFeel_; // the app's button drawing, which runs the eases
    BottomDockActiveTabResetGuardMDT resetGuard_;
    MainComponent mc_{std::make_unique<MockProviderTL>()};
    synth::TrackId a_, b_, folder_;
    synth::ClipId clip_;
    synth::LaneId lane_;
};

bool strictlyBetween(double v, double a, double b) { return v > std::min(a, b) && v < std::max(a, b); }

/** Which surfaces each cause reaches: the clip's own mute dims its clip only; a solo elsewhere lights no M. */
std::vector<Surface> surfacesFor(Cause cause) {
    switch (cause) {
    case Cause::clip:
        return {Surface::clips};
    case Cause::soloElsewhere:
        return {Surface::headerSwatch, Surface::clips, Surface::laneHeader}; // the mixer shows solo on its strips' S
    default:
        return {Surface::headerSwatch, Surface::clips, Surface::mixerStrip, Surface::laneHeader, Surface::muteButton};
    }
}

} // namespace

} // namespace mute_glide_test

using mute_glide_test::Cause;
using mute_glide_test::MuteRig;
using mute_glide_test::nameOf;
using mute_glide_test::strictlyBetween;
using mute_glide_test::surfacesFor;

// Regression test for FRO2866: a mute switched the stripe, swatch and clips to the dimmed colour in one frame.
TEST(MuteGlideSurfaces, EverySurfaceFadesAMuteForwardAndBackOnUndoForEveryCause) {
    for (const auto cause : {Cause::own, Cause::folder, Cause::clip, Cause::soloElsewhere}) {
        for (const auto surface : surfacesFor(cause)) {
            SCOPED_TRACE(std::string(nameOf(surface)) + " / " + nameOf(cause));
            MuteRig rig(cause == Cause::folder);
            const double unmuted = rig.drawn(surface);
            EXPECT_GE(unmuted, 0.0) << "the surface is on screen";
            if (unmuted < 0.0)
                continue;

            rig.apply(cause);
            const double mid = rig.drawn(surface);
            rig.stepMid();
            const double partway = rig.drawn(surface);
            rig.settle();
            const double muted = rig.drawn(surface);
            EXPECT_NE(muted, unmuted) << "the mute changes how the surface is drawn";
            if (muted == unmuted)
                continue;
            EXPECT_TRUE(strictlyBetween(partway, unmuted, muted) || strictlyBetween(mid, unmuted, muted))
                << "a frame between unmuted " << unmuted << " and muted " << muted << "; saw " << mid << " then "
                << partway;

            EXPECT_TRUE(rig.undo());
            const double undone = rig.drawn(surface); // the first paint after the undo (an M's ease starts there)
            rig.stepMid();
            const double back = rig.drawn(surface);
            EXPECT_TRUE(strictlyBetween(back, unmuted, muted) || strictlyBetween(undone, unmuted, muted))
                << "undo fades back too; saw " << undone << " then " << back;
            rig.settle();
            EXPECT_EQ(rig.drawn(surface), unmuted) << "and lands where it started";
        }
    }
}
