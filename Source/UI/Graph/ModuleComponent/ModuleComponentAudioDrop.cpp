// ModuleComponentAudioDrop.cpp -- the Sampler's and Drum Kit's chrome creation (SamplerChrome, DrumKitChrome) plus
// audio-file drag-and-drop for both the Sampler and the Wavetable oscillator's file targets. ModuleComponent is
// declared in ModuleComponent.h; the rest of its implementation lives in the sibling ModuleComponent*.cpp units next to
// this one.
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponent.h"
#include "Modules/SamplerModule.h"
#include "Transport/TransportService.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/DrumSequencerLink.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModuleComponent/CardKnobSlider.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <utility>

namespace {
// The outermost folded macro a module sits in, or null: the canvas shows the module as that macro's card.
const synth::Macro* outermostFoldedMacro(GraphEditor& editor, const juce::AudioProcessorGraph::Node& node) {
    const synth::Macro* collapsed = nullptr;
    auto& macros = editor.getMacros();
    for (const auto* macro = macros.findByMember(node.properties["uuid"].toString()); macro != nullptr;
         macro = macro->parentId.isEmpty() ? nullptr : macros.find(macro->parentId))
        if (macro->collapsed)
            collapsed = macro;
    return collapsed;
}

// The card a Drum Kit pad's canvas mark rings: the module's own card, or its folded macro's card.
juce::Component* cardShowingModule(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(id);
    if (node == nullptr)
        return nullptr;
    if (const auto* collapsed = outermostFoldedMacro(editor, *node); collapsed != nullptr)
        return editor.getMacroController().getMacroCard(collapsed->id);
    for (auto* comp : editor.getModuleComponents())
        if (comp != nullptr && comp->getNodeId() == id)
            return comp;
    return nullptr;
}
} // namespace

void ModuleComponent::createSamplerControls() {
    synth::ui::InstrumentChrome::Host host{this, undoManager, &owner.getAudioEngine().getGraph(), {}};
    host.openSoundPacks = [this] {
        if (owner.drumKit.openSoundPacks)
            owner.drumKit.openSoundPacks();
    };
    host.addControl = [this](juce::Slider& control, synth::ui::CardControlGestures& gestures,
                             juce::RangedAudioParameter& param, juce::Label& caption) {
        sliders.add(&control);
        sliderParams.add(&param);
        sliderLabels.add(&caption);
        control.addMouseListener(this, false);
        registerMidiLearnable(control, &param);
        wireCardControlGestures(control, gestures, &param);
    };
    if (auto* sampler = dynamic_cast<SamplerModule*>(module)) {
        host.cableEndsMove = [this] {
            syncModDotButtons();
            owner.notifyModuleContentChanged();
        };
        host.cableEndsGlide = [this] { glideCableEnds(); };
        host.repaintLive = [this](juce::Rectangle<int> area) {
            if (rasterCache != nullptr)
                rasterCache->repaintLive(area);
            else
                repaint(area);
        };
        host.isParkedCableDot = [this](juce::Point<int> p) { return parkedDotChannelAt(p).has_value(); };
        instrumentChrome_ = std::make_unique<synth::ui::SamplerChrome>(host, *sampler);
    } else if (auto* kit = dynamic_cast<DrumKitModule*>(module)) {
        // The body re-reads its conditions when the instrument changes.
        host.kitChanged = [this] {
            if (cardBody_ != nullptr)
                cardBody_->refreshConditions();
        };
        host.drumMachineAvailable = [this] { return owner.drumKit.hasTrack && owner.drumKit.hasTrack(nodeId); };
        host.clipsPlay = [this] { return owner.drumKit.clipsPlay && owner.drumKit.clipsPlay(nodeId); };
        host.drumSequencerCabled = [this] {
            return synth::ui::drumSequencerPlaying(owner.getAudioEngine().getGraph(), nodeId) !=
                   juce::AudioProcessorGraph::NodeID{};
        };
        host.openDrumMachine = [this] {
            if (owner.drumKit.hasTrack && owner.drumKit.hasTrack(nodeId)) {
                if (owner.drumKit.openDrumMachine)
                    owner.drumKit.openDrumMachine(nodeId);
                return;
            }
            const auto* button = instrumentChrome_ != nullptr ? instrumentChrome_->editorButton() : nullptr;
            synth::ui::openDrumSequencerForKit(owner, nodeId,
                                               button != nullptr ? button->getBounds() + getPosition() : getBounds());
        };
        host.confirmHidePad = [this](int note, const juce::String& padName, std::function<void()> proceed) {
            if (owner.drumKit.confirmHidePad)
                owner.drumKit.confirmHidePad(nodeId, note, padName, std::move(proceed));
            else
                proceed();
        };
        host.userSettings = [this] { return owner.drumKit.userSettings ? owner.drumKit.userSettings() : nullptr; };
        host.noteCableColour = [this] {
            GraphEditor::VisibleCable note; // coloured as the MIDI cable a track would draw from a kit
            note.signal = synth::ui::CableSignal::Midi;
            note.sourceCategory = synth::ui::categoryFor(ModuleType::DrumKit);
            return owner.colourForCable(note);
        };
        host.relayout = [this] {
            updateLayout();
            owner.handleModuleResized(this);
            repaint();
        };
        host.songKey = [this] { return owner.getAudioEngine().getTransport().getDocumentState().songKey; };
        host.showNode = [this](juce::AudioProcessorGraph::NodeID id) { showModuleOnCanvas(owner, id); };
        host.cardShowing = [this](juce::AudioProcessorGraph::NodeID id) { return cardShowingModule(owner, id); };
        host.rebindLearnable = [this](juce::Component& knob, juce::RangedAudioParameter* param) {
            rebindMidiLearnable(knob, param);
        };
        // A pad knob has no fixed parameter: destChannelForKnob reads the pad it shows now from the registry.
        host.wireKnob = [this](synth::ui::CardKnobSlider& knob) { wireCardControlGestures(knob, knob, nullptr); };
        host.cableEndsMove = [this] { glideCableEnds(); };
        host.isParkedCableDot = [this](juce::Point<int> p) { return parkedDotChannelAt(p).has_value(); };
        instrumentChrome_ = std::make_unique<synth::ui::DrumKitChrome>(host, *kit);
    }
}

// An instrument pad's Open: selects its module and centres the canvas on it (on its collapsed macro when it sits in
// one), then gives the card keyboard focus so the next keys act on it.
void ModuleComponent::showModuleOnCanvas(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(id);
    if (node == nullptr)
        return;
    editor.selectModule(id, false);
    if (const auto* collapsed = outermostFoldedMacro(editor, *node); collapsed != nullptr) {
        editor.flyViewTo(collapsed->bounds.toFloat().getCentre());
        return;
    }
    for (auto* comp : editor.getModuleComponents())
        if (comp != nullptr && comp->getNodeId() == id) {
            editor.flyViewTo(comp->getBounds().toFloat().getCentre());
            comp->grabKeyboardFocus();
        }
}

bool ModuleComponent::isInterestedInFileDrag(const juce::StringArray& files) {
    // Only a Sampler or a Wavetable accepts a file drop. Returning false for everything else
    // matters: JUCE walks up the hierarchy for an interested target, so a wav dropped on an
    // Oscillator falls through to GraphEditor, which spawns a new Sampler for it instead of
    // doing nothing.
    if (dynamic_cast<WavetableOscillatorModule*>(module) != nullptr) {
        for (const auto& path : files)
            if (WavetableOscillatorModule::isSupportedWavetableFile(juce::File(path)))
                return true;
        return false;
    }

    return instrumentChrome_ != nullptr && instrumentChrome_->isInterestedInDrop(files);
}

void ModuleComponent::fileDragEnter(const juce::StringArray& files, int, int) {
    if (instrumentChrome_ != nullptr)
        instrumentChrome_->dragEntered(files);
    if (!fileDragHighlight) {
        fileDragHighlight = true;
        repaint();
    }
}

void ModuleComponent::setClipDropOver(bool over) {
    if (std::exchange(fileDragHighlight, over) != over)
        repaint();
}

void ModuleComponent::fileDragExit(const juce::StringArray&) {
    if (instrumentChrome_ != nullptr)
        instrumentChrome_->dragLeft();
    if (fileDragHighlight) {
        fileDragHighlight = false;
        repaint();
    }
}

void ModuleComponent::filesDropped(const juce::StringArray& files, int, int) {
    fileDragHighlight = false;

    // A wavetable card takes the first readable file and imports it through exactly the same
    // path as the Load button, so the Import mode applies to drops too.
    if (dynamic_cast<WavetableOscillatorModule*>(module) != nullptr) {
        for (const auto& path : files) {
            const juce::File file(path);
            if (!WavetableOscillatorModule::isSupportedWavetableFile(file))
                continue;

            if (loadWavetableIntoModule(file))
                refreshWavetableLabel();
            else
                refreshWavetableLabel("Could not read " + file.getFileName());
            repaint();
            return;
        }
        repaint();
        return;
    }

    auto* sampler = dynamic_cast<SamplerModule*>(module);
    if (sampler == nullptr) {
        repaint();
        return;
    }

    // An .sfz, or two or more recordings, become an instrument (SamplerChrome::dropFiles). One recording is a
    // sample: the first playable file is used. Dropping several onto the canvas (rather than onto a module)
    // creates one Sampler each; that path lives in GraphEditor.
    if (instrumentChrome_ != nullptr && instrumentChrome_->dropFiles(files)) {
        repaint();
        return;
    }
    for (const auto& path : files) {
        const juce::File file(path);
        if (!SamplerModule::isSupportedAudioFile(file))
            continue;

        // One undo step, so a Cmd+Z puts the previous sample back; a drop from the OS and a dragged Sound both land
        // here.
        if (auto* chrome = dynamic_cast<synth::ui::SamplerChrome*>(instrumentChrome_.get()))
            chrome->loadSampleUndoably(file);
        else if (sampler->loadSampleFile(file))
            refreshSampleLabel();
        else
            refreshSampleLabel("Could not read " + file.getFileName());
        return;
    }

    repaint();
}

void ModuleComponent::refreshSampleLabel(const juce::String& fallbackMessage) {
    if (instrumentChrome_ != nullptr)
        instrumentChrome_->refreshSampleLabel(fallbackMessage);
}

// A project opened on screen decodes its samples and wavetables after the cards exist (DeferredAssetLoads.h): the
// waveform and frame views follow the module on their own ticks, but the file-name labels are only ever set here.
void ModuleComponent::refreshLoadedFileLabels() {
    if (instrumentChrome_ != nullptr)
        instrumentChrome_->refreshLoaded();
    refreshWavetableLabel();
}
