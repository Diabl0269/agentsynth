// ModuleComponentLfoCard.cpp -- the LFO card's Custom-waveform section: the Grid/
// Shapes/Tools toolbar and the curve editor. What the curve shows and where its edits go is the morph card's
// (MorphShapesCard, ShownShapeCurve). ModuleComponent is declared in ModuleComponent.h; the rest of its
// implementation lives in the sibling ModuleComponent*.cpp units next to this one.
// ModuleComponentEnvelopeCard.cpp is the pattern this
// mirrors throughout.
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/LFOModule.h"
#include "Modules/Snapshots/RestingValue.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveGridNoteLength.h"
#include "UI/ModuleViews/ModReadout/ModReadoutCard.h"
#include "UI/ModuleViews/ShapeEditor/ShownShapeCurve.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

using namespace detail;
using synth::LfoCustomWave;
using synth::ui::CurveHitKind;
using synth::ui::CurveHitResult;

namespace {

constexpr int kLfoWaveGraphHeight = 150;
constexpr int kLfoGridComboWidth = 96;
constexpr int kLfoToolbarButtonWidth = 74;
constexpr int kLfoToolbarGap = 6;

// Preset/tool display names, index-parallel to synth::LfoCustomWave::Preset and the 0-3 range of
// synth::LfoCustomWave::Tool (index 4 is "Reset to Default", handled outside the enum -- see
// ModuleComponent::applyLfoWaveTool). Plain ASCII only (Source/CLAUDE.md).
const char* const kLfoPresetNames[] = {"Triangle",  "Ramp Up",   "Ramp Down", "Square",
                                       "Pulse 1/4", "Steps (4)", "Soft Sine"};
const char* const kLfoToolNames[] = {"Invert", "Reverse", "Straighten", "Clear", "Reset to Default"};
LFOModule* asLfo(juce::AudioProcessor* module) { return dynamic_cast<LFOModule*>(module); }

} // namespace

void ModuleComponent::createLfoCardControls() {
    auto* lfo = asLfo(module);
    if (lfo == nullptr)
        return;

    lfoCurveEditor = std::make_unique<synth::ui::CurveEditorComponent>();
    lfoCurveEditor->setTitle("LFO custom wave");
    lfoCurveEditor->setVisibleRangeOverride(1.0);
    lfoCurveEditor->setZeroSegmentPx(0.0f);
    lfoCurveEditor->setTimeLabelFormatter([](double) { return juce::String(); });
    lfoCurveEditor->setGrid(synth::ui::CurveEditorComponent::CurveGrid{8, 8});
    lfoCurveEditor->setSnapToGrid(true);
    lfoCurveEditor->setVisible(false); // syncLfoCustomSectionVisibility() decides the real state
    addChildComponent(lfoCurveEditor.get());

    lfoCurveEditor->onContextMenu = [this](const juce::MouseEvent&, CurveHitResult hit) {
        showLfoWaveContextMenu(hit);
    };

    lfoGridCombo = std::make_unique<synth::ui::NoteLengthBox>();
    synth::ui::curvegrid::setUpNoteLengthBox(*lfoGridCombo);
    lfoGridCombo->setCurrentName(synth::ui::curvegrid::defaultNoteLengthName(), juce::dontSendNotification);
    lfoGridCombo->setTitle("LFO custom wave grid");
    lfoGridCombo->setTooltip("Grid: the snap grid of the custom wave editor");
    lfoGridCombo->onChange = [this] {
        if (lfoGridCombo != nullptr)
            setLfoGridDivisions(synth::ui::curvegrid::noteLengthDivisions(lfoGridCombo->getCurrentName()));
    };
    addChildComponent(lfoGridCombo.get()); // the custom section's fade shows it

    lfoShapesButton = std::make_unique<juce::TextButton>("Shapes");
    lfoShapesButton->onClick = [this] {
        juce::PopupMenu menu;
        juce::Component::SafePointer<ModuleComponent> safeThis(this);
        for (int i = 0; i < (int)std::size(kLfoPresetNames); ++i)
            menu.addItem(kLfoPresetNames[i], [safeThis, i] {
                if (safeThis != nullptr)
                    safeThis->applyLfoWavePreset(i);
            });
        showContextMenuHook_(menu);
    };
    addChildComponent(lfoShapesButton.get());

    lfoToolsButton = std::make_unique<juce::TextButton>("Tools");
    lfoToolsButton->onClick = [this] {
        juce::PopupMenu menu;
        juce::Component::SafePointer<ModuleComponent> safeThis(this);
        for (int i = 0; i < (int)std::size(kLfoToolNames); ++i)
            menu.addItem(kLfoToolNames[i], [safeThis, i] {
                if (safeThis != nullptr)
                    safeThis->applyLfoWaveTool(i);
            });
        showContextMenuHook_(menu);
    };
    addChildComponent(lfoToolsButton.get());
    modReadout_ = std::make_unique<synth::ui::ModReadoutCard>(*this, owner, nodeId, lfoCurveEditor.get(), true);
    modReadout_->toolButton().setVisible(false);
    attachBlockFade(lfoFade_, {lfoCurveEditor.get(), lfoGridCombo.get(), lfoShapesButton.get(), lfoToolsButton.get(),
                               &modReadout_->toolButton()});

    syncLfoCustomSectionVisibility();

    // createControls()'s own tail already ran updateLayout() once, before these children existed
    // -- mirrors createEnvelopeCardControls()'s identical need.
    updateLayout();
}

void ModuleComponent::syncLfoCustomSectionVisibility() {
    auto* lfo = asLfo(module);
    if (lfoCurveEditor == nullptr || lfo == nullptr)
        return;

    auto* shapeParam = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, "shape"));
    const bool isCustom =
        shapeParam != nullptr && juce::roundToInt(shapeParam->convertFrom0to1(synth::restingValueOf(*shapeParam))) ==
                                     LFOModule::kCustomShapeIndex;

    auto* bipolarParam = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module, "bipolar"));
    const bool bipolar = bipolarParam != nullptr && synth::restingValueOf(*bipolarParam) >= 0.5f;
    lfoCurveEditor->setFillBaselineLevel(bipolar ? 0.5f : 0.0f);

    // The editor and its toolbar fade in and out with their height (docs/layout/animation.md#fading-things-in-and-out).
    fadeBlock(lfoFade_, isCustom);
    if (morphCard_ != nullptr)
        morphCard_->getShownCurve().sync(); // the curve is on screen now: it reads the blend it skipped while hidden
}

// Every edit below goes to the shape on screen through the morph card, which refuses it while the blend is shown.
void ModuleComponent::applyLfoWavePreset(int presetIndex) {
    if (morphCard_ != nullptr && presetIndex >= 0 && presetIndex < (int)std::size(kLfoPresetNames))
        morphCard_->getShownCurve().edit(
            [presetIndex](LfoCustomWave& wave) { wave = LfoCustomWave::preset((LfoCustomWave::Preset)presetIndex); });
}

void ModuleComponent::applyLfoWaveTool(int toolIndex) {
    if (morphCard_ != nullptr && toolIndex >= 0 && toolIndex < (int)std::size(kLfoToolNames))
        morphCard_->getShownCurve().edit([toolIndex](LfoCustomWave& wave) {
            if (toolIndex == 4) // Reset to Default
                wave = LfoCustomWave::defaultWave();
            else
                wave.apply((LfoCustomWave::Tool)toolIndex);
        });
}

bool ModuleComponent::lfoShowsBlend() const { return morphCard_ != nullptr && morphCard_->shownShape() < 0; }

/** Shapes and Tools change one shape, so they grey while the curve is the blend. */
void ModuleComponent::syncLfoShapeButtons() {
    if (lfoShapesButton == nullptr || lfoToolsButton == nullptr)
        return;
    const bool blend = lfoShowsBlend();
    lfoShapesButton->setEnabled(!blend);
    lfoToolsButton->setEnabled(!blend);
    const juce::String refused = synth::ui::MorphShapesCard::kClickADotFirst;
    synth::ui::setButtonTooltip(*lfoShapesButton, blend ? refused : "Replace the curve with a ready-made wave");
    synth::ui::setButtonTooltip(*lfoToolsButton, blend ? refused : "Invert, reverse, straighten or clear the curve");
}

void ModuleComponent::setLfoGridDivisions(int n) {
    if (lfoCurveEditor != nullptr)
        synth::ui::curvegrid::applyDivisions(*lfoCurveEditor, n, synth::ui::CurveEditorComponent::CurveGrid{4, 2});
}

void ModuleComponent::showLfoWaveContextMenu(CurveHitResult hit) {
    if (lfoCurveEditor == nullptr)
        return;

    juce::PopupMenu menu;
    juce::Component::SafePointer<ModuleComponent> safeThis(this);

    if (hit.kind == CurveHitKind::Node) {
        const bool canDelete = lfoCurveEditor->getModel().canRemovePoint(hit.index);
        const int index = hit.index;
        const auto deletePoint = [safeThis, index] {
            if (safeThis != nullptr && safeThis->lfoCurveEditor != nullptr)
                safeThis->lfoCurveEditor->removeNode(index);
        };
        synth::ui::addDestructiveItem(menu, "Delete Point", deletePoint, canDelete);
        menu.addSeparator();
    }

    const bool editable = !lfoShowsBlend();
    juce::PopupMenu shapesMenu;
    for (int i = 0; i < (int)std::size(kLfoPresetNames); ++i)
        shapesMenu.addItem(kLfoPresetNames[i], [safeThis, i] {
            if (safeThis != nullptr)
                safeThis->applyLfoWavePreset(i);
        });
    menu.addSubMenu("Shapes", shapesMenu, editable);

    for (int i = 0; i < (int)std::size(kLfoToolNames); ++i)
        menu.addItem(kLfoToolNames[i], editable, false, [safeThis, i] {
            if (safeThis != nullptr)
                safeThis->applyLfoWaveTool(i);
        });

    juce::PopupMenu gridMenu;
    for (const auto& name : synth::ui::curvegrid::noteLengthNames()) {
        const int divisions = synth::ui::curvegrid::noteLengthDivisions(name);
        gridMenu.addItem(name, [safeThis, divisions] {
            if (safeThis != nullptr)
                safeThis->setLfoGridDivisions(divisions);
        });
    }
    menu.addSubMenu("Grid", gridMenu);
    juce::PopupMenu markerMenu;
    synth::ui::addCurveMarkerStyleItems(markerMenu, markerStyleSettings());
    menu.addSubMenu("Marker", markerMenu);

    showContextMenuHook_(menu);
}

int ModuleComponent::layoutLfoCustomWaveSection(int y, int contentX, int contentW, bool apply) {
    if (lfoCurveEditor == nullptr || !lfoCurveEditor->isVisible())
        return y;

    // The section fades with its gap under the body controls, so the toolbar never touches the Morph value boxes.
    y += blockHeight(lfoFade_, synth::cardbody::gapUnderBodyControls(false));

    // Each part takes its height in step with the fade, so the rows under the section slide.
    if (apply) {
        const int rowH = blockHeight(lfoFade_, kRowHeight);
        // The grid box is as wide as its longest name ("Grid 1/128T"); the two buttons share what is left.
        const int gridWidth =
            juce::jmax(kLfoGridComboWidth, synth::theme::AppLookAndFeel::comboBoxWidthToFitItems(*lfoGridCombo));
        constexpr int kReadoutSide = synth::ui::ModReadoutCard::kSide;
        const int buttonWidth =
            juce::jlimit(40, kLfoToolbarButtonWidth, (contentW - gridWidth - kReadoutSide - 2 * kLfoToolbarGap) / 2);
        int x = contentX;
        lfoGridCombo->setBounds(x, y, gridWidth, rowH);
        x += gridWidth + kLfoToolbarGap;
        lfoShapesButton->setBounds(x, y, buttonWidth, rowH);
        x += buttonWidth + kLfoToolbarGap;
        lfoToolsButton->setBounds(x, y, buttonWidth, rowH);
        modReadout_->toolButton().setBounds(
            juce::Rectangle<int>(kReadoutSide, kReadoutSide)
                .withPosition(contentX + contentW - kReadoutSide + synth::ui::kCardChipRoom,
                              y + (rowH - kReadoutSide) / 2));
    }
    y += blockHeight(lfoFade_, kRowHeight + synth::cardbody::kBlockGap);

    if (morphCard_ != nullptr)
        y = morphCard_->layoutNameLine(y, contentX, contentW, apply);
    if (apply)
        lfoCurveEditor->setBounds(contentX, y, contentW, blockHeight(lfoFade_, kLfoWaveGraphHeight));
    y += blockHeight(lfoFade_, kLfoWaveGraphHeight + synth::cardbody::kBlockGap);

    return y;
}
