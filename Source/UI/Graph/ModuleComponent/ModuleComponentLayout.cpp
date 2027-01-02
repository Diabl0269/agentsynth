// ModuleComponentLayout.cpp -- the generic auto-layout pass: per-module-type sizing dispatch
// (updateLayout), the macro-port docked widget's size, the content-top-Y/input-column helpers,
// and the default body-content layout shared by most module cards, plus where a modulation cable ends while its knob
// is out of view (docs/layout/cables.md#knob-landing). ModuleComponent is declared
// in ModuleComponent.h; the rest of its implementation lives in the sibling ModuleComponent*.cpp
// units next to this one.
#include "DualIOJackGlide.h"
#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/CardWidthSteps.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/FilterModule.h"
#include "Modules/ModuleBase.h"
#include "MorphShapesCard/MorphShapesCard.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/CardBody/CardBodyMeasure.h"
#include "UI/Graph/CardBody/CardBodyQueries.h"
#include "UI/Graph/CardBody/CardHeightGlide.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/GraphEditor/CableEndGlide.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/HostedOutputs/HostedOutputsStrip.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSection.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/ModuleViews/ModReadout/ModReadoutCard.h"

using namespace detail;

static_assert(ModuleComponent::kMacroPortWidgetRowStep == kMacroPortRowHeight,
              "a docked port widget's jack rows are the sidebar's rows");

// A knob that moves inside the card (a layout pass, the on-card layout editor) carries a cable's knob landing with it.
// The canvas keeps its cables between frames rather than rebuilding them every tick, so it has to hear of it. Only a
// knob: anything else moving on the card (a swap ghost, a header button) lands no cable, and telling the canvas would
// rebuild every cable for it.
void ModuleComponent::childBoundsChanged(juce::Component* child) {
    if (dynamic_cast<juce::Slider*>(child) != nullptr)
        owner.notifyModuleContentChanged();
}

void ModuleComponent::updateLayout() {
    layoutHeld_ = false; // a real measure always wins over a drawn-size hold
    if (isMacroPortType(getType(module))) {
        layoutMacroPortWidget();
        return;
    }

    if (getType(module) == ModuleType::Attenuverter) {
        setSize(40, 40);
        if (sliders.size() > 0) {
            sliders[0]->setBounds(0, 0, 40, 40);
            sliders[0]->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            sliders[0]->setColour(juce::Slider::rotarySliderFillColourId, juce::Colours::yellow);
            if (sliderLabels.size() > 0)
                sliderLabels[0]->setVisible(false);
        }
        return;
    }

    // The Macros bank is a data-driven card like the rest: its body (the Controllers count and the knobs shown) is the
    // generic path below, and the Controllers count changes the height through the body's own rules.

    // ADSR does not measure itself: its envelope graph is a view of the card body, its stage faders
    // and Time/Tempo switch items of the body's layout, so it takes the generic path below.

    // Parametric EQ is double-width with a bespoke band grid, so it measures itself.
    if (getType(module) == ModuleType::ParametricEQ) {
        setSize(synth::LayoutUtil::kDoubleWidth, getHeight()); // the strip wraps by the card's width, so set it first
        const int eqHeight = parametricEQHeight();
        setSize(synth::LayoutUtil::kDoubleWidth, heightGlide_ ? heightGlide_->heightFor(eqHeight) : eqHeight);
        resized();
        return;
    }

    // The Wavetable card carries 15 knobs, 8 combos and 16 input jacks, so it goes double-width: its
    // chrome sits beside a two-column jack gutter and its body's runs take their wide-card branches
    // (doubled knob columns, paired combos). At single width the same content would run past 1150px.
    const auto type = getType(module);
    // A lane grid that needs more than the single width widens its card (CardBodyMeasure asks the same function).
    const int lanesWidth = cardBody_ != nullptr ? synth::cardBodyLaneWidthNeeded(cardBody_->getPlan()) : 0;
    // The layout's own width step (docs/layout/card-width-steps.md) widens the card past what its content needs, never
    // narrows it below that.
    const int cardWidth = synth::cardwidth::widthFor(synth::cardContentWidth(type, lanesWidth),
                                                     cardBody_ != nullptr ? cardBody_->widthStep() : std::nullopt);

    // Width must be final before measuring: the slider grid wraps on it.
    if (getWidth() != cardWidth)
        setSize(cardWidth, juce::jmax(getHeight(), 100));

    const int bodyHeight = layoutDefaultContent(/*apply*/ false);
    if (heightGlide_ != nullptr)
        heightGlide_->aimWidth(cardWidth);
    setSize(cardWidth, heightGlide_ ? heightGlide_->heightFor(std::max(100, bodyHeight))
                                    : std::max(100, bodyHeight)); // the Macros bank's count glides
    resized();
    // A width still gliding: the body stays laid out at the final width under the drawn edge.
    if (const auto held = heightGlide_ != nullptr ? heightGlide_->heldSize() : std::nullopt) {
        layoutHeld_ = true;
        setSize(held->x, held->y);
    }
}

// The neighbours move once, for the size the card ends at: a growth asks now, a shrink when the glide has landed.
void ModuleComponent::makeRoomAtFinalSize() {
    const auto drawn = juce::Point<int>(getWidth(), getHeight());
    const auto target = heightGlide_ != nullptr && heightGlide_->isGliding() ? heightGlide_->targetSize() : drawn;
    setSize(std::max(drawn.x, target.x), std::max(drawn.y, target.y));
    owner.handleModuleResized(this);
    setSize(drawn.x, drawn.y);
}

void ModuleComponent::layOutAtWidth(int width) {
    layoutHeld_ = false;
    setSize(width, juce::jmax(getHeight(), 100)); // measuring wraps on the width
    setSize(width, std::max(100, layoutDefaultContent(/*apply*/ false)));
    resized();
}

// The Macros bank's height glide (docs/layout/animation.md, "Macros count").
synth::CardHeightGlide& ModuleComponent::heightGlideForTest() {
    if (heightGlide_ == nullptr)
        heightGlide_ = std::make_unique<synth::CardHeightGlide>(*this);
    return *heightGlide_;
}

// A Macros bank's height change glides (CardHeightGlide), and so does a Dual I/O change's (its jacks glide with it),
// and any card's width change (a lane that gains or loses a column). The neighbours are asked for room as the card is
// measured at its final size (a growth when the glide starts or is re-aimed larger), and again when it has landed; the
// routings left on the jacks that vanished go at once. Any other change, and a card off screen, lands at once like
// updateLayout().
bool ModuleComponent::updateLayoutGliding() {
    const bool tallCard = getType(module) == ModuleType::MacroControl || getType(module) == ModuleType::ParametricEQ ||
                          (dualIOGlide_ != nullptr && dualIOGlide_->isCapturing());
    const bool gliding = heightGlide_ != nullptr && heightGlide_->isGliding();
    const auto from = juce::Point<int>(getWidth(), getHeight());
    const auto aimedBefore = gliding ? heightGlide_->targetSize() : from;
    updateLayout();
    if (heightGlide_ != nullptr && heightGlide_->isGliding()) { // a measure re-aimed it, or an earlier one began it
        const auto target = heightGlide_->targetSize();
        if (target.x > aimedBefore.x || target.y > aimedBefore.y)
            makeRoomAtFinalSize();
        return true;
    }
    const auto to = juce::Point<int>(getWidth(), getHeight());
    if (from == to || (!tallCard && from.x == to.x) || !heightGlideForTest().canGlide())
        return false;
    if (to.x > from.x || to.y > from.y)
        owner.handleModuleResized(this); // measured at the final size
    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    layoutHeld_ = from.x != to.x; // the body keeps the final layout while the drawn edge travels
    heightGlide_->beginSize(
        from, to,
        [safeThis] {
            if (safeThis != nullptr && safeThis->layoutHeld_)
                safeThis->owner.notifyModuleContentChanged();
        },
        [safeThis] {
            if (safeThis == nullptr)
                return;
            if (std::exchange(safeThis->layoutHeld_, false))
                safeThis->resized();
            safeThis->owner.handleModuleResized(safeThis.getComponent());
        });
    if (to.x < from.x || to.y < from.y)
        owner.handleModuleResized(this); // drawn at the old size: only the routings go now
    return true;
}

// Docked widget for the four macro-port types (docs/macros/ports.md#how-a-port-is-drawn): one 16px row per jack
// row, no header chrome and no body. The row count comes from the module's own visible jack count, which for a
// Mono/Poly-N port (or a MIDI port, no shape at all) is one row on each side and for Stereo is two —
// MacroInletModule/MacroOutletModule's declare-max/vary-visible mechanism keeps that in sync with the port's shape, so
// this needs no shape-aware branching of its own. The WIDTH is the sidebar strip's and is set by
// dockMacroPortWidgets (macroHullPortLayout); before the first dock the widget gets a nominal width so it is never
// zero-sized.
void ModuleComponent::layoutMacroPortWidget() {
    int rows = 1;
    if (!(module->acceptsMidi() || module->producesMidi())) {
        int numIns = 0, numOuts = 0;
        if (auto* mb = dynamic_cast<ModuleBase*>(module)) {
            numIns = mb->getVisibleInputPortCount();
            numOuts = mb->getVisibleOutputPortCount();
        }
        rows = juce::jmax(1, numIns, numOuts);
    }
    constexpr int kNominalWidth = kMacroCardStripWidth;
    setSize(getWidth() > 0 ? getWidth() : kNominalWidth, rows * kMacroPortWidgetRowStep);
}

synth::cardbody::BodyGeometry ModuleComponent::bodyGeometry() const {
    return synth::cardbody::BodyGeometry::forCardWidth(
        getWidth(), getType(module) == ModuleType::MacroControl ? synth::cardbody::kMacroJackGutter : 0);
}

juce::Rectangle<int> ModuleComponent::freePlaceArea() {
    return juce::Rectangle<int>::leftTopRightBottom(0, getContentTopY(), getWidth(), getHeight());
}

int ModuleComponent::getContentTopY() {
    int y = 38; // below the title bar (header hairline at 24 + 8px breathing room + jack radius)
    // The Macros card's body sits beside its jacks, in the card's right-edge gutter, so it starts under the header;
    // the card's height still clears the lowest jack (layoutDefaultContent).
    if (getType(module) == ModuleType::MacroControl)
        return y;
    if (module->acceptsMidi() || module->producesMidi())
        y += 30; // the "Midi In"/"Midi Out" row (one row, also when a card both takes and makes MIDI)

    int numOuts = module->getTotalNumOutputChannels();
    if (auto* mb = dynamic_cast<ModuleBase*>(module)) {
        numOuts = mb->getVisibleOutputPortCount();
    }

    // Clears the last DRAWN input jack, not the last VISIBLE one -- a knob-bound jack (see
    // isInputJackKnobBound) draws no gutter row at all, so a card whose only inputs are knob-bound
    // reserves no dead space here for them. Ask for the real jack positions instead of
    // recomputing them: a port label box spans centre ± 10, so clear the lowest jack by a little
    // more than that. The LAST drawn input is not necessarily the lowest once the gutter has more
    // than one column (an odd jack count leaves the second column a row short), so take the
    // maximum over all of them.
    for (int i : drawnInputJackIndices())
        y = std::max(y, getPortCenter(i, true).y + kPortLabelClearance);
    if (numOuts > 0)
        y = std::max(y, getPortCenter(numOuts - 1, false).y + kPortLabelClearance);
    if (hostedOutputs_ != nullptr) // the fold line and the aux rows, as far down as they are right now
        y = std::max(y, hostedOutputs_->bottomCentreY() + kPortLabelClearance);

    return y;
}

int ModuleComponent::getInputPortColumns() const {
    // Only the Wavetable card needs this today: 16 CV jacks in one column would set a ~390px
    // floor on the card height before any control is placed. Keyed off the DRAWN jack count
    // (a knob-bound jack draws no gutter row, so it must not count towards this threshold)
    // rather than the type so a future high-jack module gets the same treatment for free.
    // The EQ's curve fills the space between its two gutters, so its jacks stay one column and the card grows instead.
    if (getWidth() >= synth::LayoutUtil::kDoubleWidth && getType(module) != ModuleType::ParametricEQ)
        if ((int)drawnInputJackIndices().size() > 10)
            return 2;
    return 1;
}

int ModuleComponent::layoutDefaultContent(bool apply) {
    const int width = getWidth();

    // Everything here sits BELOW the last jack (getContentTopY), so the narrow gutters that used to
    // keep content clear of the port labels are unnecessary — the body gets nearly the full card
    // width, which is what makes three knobs per row fit.
    const int contentX = kContentMargin;
    const int contentW = std::max(60, width - kContentMargin * 2);

    // Single-column widgets (combos, toggles, the load row) look stretched at full width, so they
    // stay centred in a narrower band.
    const int narrowW = std::min(contentW, kNarrowContentWidth);
    const int narrowX = contentX + (contentW - narrowW) / 2;

    int y = getContentTopY();

    y = layoutBlocksAboveBody(y, contentX, contentW, narrowX, narrowW, apply);

    y = layoutBodyControls(y, width, apply);
    if (auto* mb = dynamic_cast<ModuleBase*>(module); mb != nullptr && getType(module) == ModuleType::MacroControl)
        if (const int outs = mb->getVisibleOutputPortCount(); outs > 0) // beside the gutter, still clear of the jacks
            y = std::max(y, getPortCenter(outs - 1, false).y + kPortLabelClearance);

    y = layoutBlocksBelowBody(y, contentX, contentW, apply, apply);

    // The folded More row sits at the very bottom, under the footer rows.
    if (cardBody_ != nullptr)
        y = cardBody_->layoutMoreRow(y, synth::cardbody::BodyGeometry::forCardWidth(width), apply);

    return y + kBottomPadding;
}

// ---- The card's full-width blocks ----
// Everything outside the card body that spans the card is placed by these two functions and nowhere else, so the
// normal layout and Edit Layout's held one (layoutHeldBlocks) cannot disagree: a new block added here follows a
// previewed width without further work.

// Hosted plugin chrome, sampler and drum chrome, the wavetable view, the Filter picture, the drum pads.
int ModuleComponent::layoutBlocksAboveBody(int y, int contentX, int contentW, int narrowX, int narrowW, bool apply) {
    // --- Hosted Plugin chrome: the Open Editor / Edit Layout... row (no-op on every other module) ---
    y = layoutHostedPluginChrome(y, narrowX, narrowW, apply);

    // --- Sampler chrome: the waveform and load row, or the instrument picker and key strip ---
    if (instrumentChrome_ != nullptr)
        y = instrumentChrome_->layout(y, contentX, contentW, narrowX, narrowW, apply);

    // --- Wavetable chrome: the scanned frame view, the Table selector, the load row, the file caption ---
    if (wavetableDisplay != nullptr && loadWavetableButton != nullptr)
        y = layoutWavetableChrome(y, contentX, contentW, apply);

    // --- Filter picture: the response view on top, then the body under it ---
    if (const int picture = layoutFilterPicture(y, contentX, contentW, apply); picture > y)
        y = picture + synth::cardbody::kBlockGap;

    // --- Drum Kit pads: the count, the pad grid and the picked pad's controls, above the body so its Out lane (the
    // master Level) stays the last thing, bottom right, as on every other card ---
    if (instrumentChrome_ != nullptr)
        y = instrumentChrome_->layoutAfterChrome(y, contentX, contentW, apply);
    if (apply)
        placeEnvelopeGraphToggle(y, contentX, contentW);
    return y;
}

// The LFO curve editor, the morph card, the scope panel and (with `applyFooter`) the footer row.
int ModuleComponent::layoutBlocksBelowBody(int y, int contentX, int contentW, bool apply, bool applyFooter) {
    // LFO custom-waveform section: the Grid/Shapes/Tools toolbar, then the curve editor
    // itself while shape == Custom -- see ModuleComponentLfoCard.cpp. A no-op for every other
    // module (and for an LFO not currently on the Custom shape).
    y = layoutLfoCustomWaveSection(y, contentX, contentW, apply);

    return layoutChromeRows(y, contentX, contentW, apply, applyFooter);
}

// The blocks at the width the card is DRAWN at, while its layout is held. The body and the footer are the on-card
// editor's to glide. The blocks under the body are measured up from the card's bottom edge, so they also follow a
// previewed height.
void ModuleComponent::layoutHeldBlocks() {
    const int contentX = kContentMargin;
    const int contentW = std::max(60, getWidth() - kContentMargin * 2);
    const int narrowW = std::min(contentW, kNarrowContentWidth);
    layoutBlocksAboveBody(getContentTopY(), contentX, contentW, contentX + (contentW - narrowW) / 2, narrowW, true);

    int below = layoutBlocksBelowBody(0, contentX, contentW, false, false);
    if (cardBody_ != nullptr)
        below = cardBody_->layoutMoreRow(below, synth::cardbody::BodyGeometry::forCardWidth(getWidth()), false);
    layoutBlocksBelowBody(getHeight() - below - kBottomPadding, contentX, contentW, true, false);
}

// The panel Show Scope opens (the toggle is a chip in the card header; the Filter's Show Response / Spectrum are icons
// on its picture, the ADSR's Show Envelope Graph one above its graph).
int ModuleComponent::layoutChromeRows(int y, int contentX, int contentW, bool apply, bool applyFooter) {
    const bool footer = cardBody_ != nullptr && cardBody_->hasFooter();
    const bool footerOrModeRow = footer || (cardBody_ != nullptr && cardBody_->hasModeRow());

    // The panels below fade in and out and take their height in step (blockHeight), so what is under them slides.
    // With a footer there is no toggle row above a block, so a gap keeps it off the knob value labels above; a block
    // under another block already has the gap that block leaves.
    bool blockAbove = lfoCurveEditor != nullptr && lfoCurveEditor->isVisible();
    const auto gapAfterControls = [&] { return synth::cardbody::gapUnderBodyControls(!footerOrModeRow || blockAbove); };
    if (morphCard_ != nullptr)
        y = morphCard_->layout(y, contentX, contentW, apply, gapAfterControls());

    if (scopeComponent && scopeComponent->isVisible()) {
        // The panel is the first thing under the controls unless a toggle row (the morph card's edit row) or another
        // block already sits above it.
        const bool rowAbove = blockAbove || (morphCard_ != nullptr && morphCard_->getEditButton().isVisible());
        y += blockHeight(scopeFade_, synth::cardbody::gapUnderBodyControls(rowAbove));
        if (apply)
            scopeComponent->setBounds(contentX, y, contentW, blockHeight(scopeFade_, 100));
        y += blockHeight(scopeFade_, 100);
    }

    if (footer)
        y = cardBody_->layoutFooter(y, synth::cardbody::BodyGeometry::forCardWidth(getWidth()), applyFooter, {});
    return y;
}

// The folded More row opens under a modulation cable, so a hidden parameter's knob can still take it.
bool ModuleComponent::unfoldMoreRowForCableDrag(juce::Point<int> localPoint) {
    return cardBody_ != nullptr && cardBody_->unfoldForCableDragAt(localPoint);
}

// A card body lays out its own sections. A card without one (External MIDI's combos, a hosted plugin's
// slots) stacks its widget arrays in the generic order -- combos, toggles, knobs -- with the same runs.
int ModuleComponent::layoutBodyControls(int y, int width, bool apply) {
    using namespace synth::cardbody;
    auto g = BodyGeometry::forCardWidth(width, getType(module) == ModuleType::MacroControl ? kMacroJackGutter : 0);
    if (apply)
        g.freeArea = freePlaceArea();
    // The LFO's Shape row button takes its room in step with the custom curve's fade: none while the toolbar shows.
    const bool shapeRowButton = modReadout_ != nullptr && modReadout_->shapeRowButton() != nullptr;
    constexpr int kLead = synth::ui::kCardChipSide + synth::ui::kCardChipRoom;
    if (shapeRowButton)
        g.modeSelectorLead = kLead - blockHeight(lfoFade_, kLead);
    if (cardBody_ != nullptr) {
        const int bottom = cardBody_->layout(y, g, apply);
        const auto band = synth::cardBodyModeRowBand(*cardBody_);
        if (apply && shapeRowButton && band.has_value()) {
            auto& button = *modReadout_->shapeRowButton();
            button.setBounds(g.contentX - synth::ui::kCardChipRoom,
                             band->getEnd() - kRowHeight / 2 - synth::ui::ModReadoutCard::kSide / 2,
                             synth::ui::ModReadoutCard::kSide, synth::ui::ModReadoutCard::kSide);
            modReadout_->setShapeRowAlpha((float)g.modeSelectorLead / (float)kLead);
        }
        return bottom;
    }

    std::vector<CaptionedWidget> combos, knobs;
    for (int i = 0; i < comboBoxes.size(); ++i)
        combos.emplace_back(comboBoxes[i], comboLabels[i]);
    for (int i = 0; i < sliders.size(); ++i)
        knobs.emplace_back(sliders[i], sliderLabels[i]);
    std::vector<juce::Component*> toggleRow(toggles.begin(), toggles.end());
    y = layoutChoiceRun(combos, y, g, apply);
    y = layoutToggleRun(toggleRow, y, g, apply);
    return layoutKnobRun(knobs, kKnobColumns, y, g, apply);
}

namespace {

// The Wavetable chrome's rows, top to bottom; its stack starts kWavetableChromeTopY down a double-width
// card (just under the header, beside the jack gutter).
constexpr int kWavetableChromeTopY = 60;
constexpr int kWavetableDisplayStep = kWaveformHeight + 8;
constexpr int kWavetableTableStep = kLabelHeight + kRowHeight + 6;
constexpr int kWavetableLoadRowStep = kRowHeight + 4;
constexpr int kWavetableCaptionStep = kLabelHeight + 8;

} // namespace

int ModuleComponent::wavetableChromeBottomY() {
    return kWavetableChromeTopY + kWavetableDisplayStep + kWavetableTableStep + kWavetableLoadRowStep +
           kWavetableCaptionStep;
}

// The port labels only occupy a narrow gutter down each edge, so on a double-width card this chrome sits
// BESIDE the jack stack, starting just under the header, instead of below all of it -- the same reclaim
// the Parametric EQ card makes for its response curve. The Table selector belongs with the display it
// drives. One button row, not two: [Load...] [Folder...] [<] [>], with the file caption on its own line
// under them so a long wavetable name is readable instead of ellipsised. Beside the ports the body still
// cannot start above the last jack; below them the chrome simply pushes it down.
int ModuleComponent::layoutWavetableChrome(int y, int contentX, int contentW, bool apply) {
    constexpr int kPortGutterWidth = 88;
    const bool besidePorts = getWidth() >= synth::LayoutUtil::kDoubleWidth;
    // Every input column is on the left, so the chrome has to clear all of them.
    const int inputGutter = kPortGutterWidth + (getInputPortColumns() - 1) * kPortColumnStride;
    const int chromeX = besidePorts ? (contentX + inputGutter) : contentX;
    const int chromeW = besidePorts ? std::max(120, contentW - inputGutter - kPortGutterWidth) : contentW;
    int chromeY = besidePorts ? kWavetableChromeTopY : y;

    if (apply)
        wavetableDisplay->setBounds(chromeX, chromeY, chromeW, kWaveformHeight);
    chromeY += kWavetableDisplayStep;

    // The Table selector, built before the body's combos (createWavetableTableSelector).
    if (apply && !comboParams.isEmpty() && comboParams[0] != nullptr && comboParams[0]->paramID == "table") {
        comboLabels[0]->setBounds(chromeX, chromeY, chromeW, kLabelHeight);
        comboBoxes[0]->setBounds(chromeX, chromeY + kLabelHeight, chromeW, kRowHeight);
    }
    chromeY += kWavetableTableStep;

    if (apply && wavetableFolderButton != nullptr) {
        constexpr int kStepButtonW = 28;
        constexpr int kGap = 4;
        const int stepped = (kStepButtonW + kGap) * 2;
        const int remaining = std::max(80, chromeW - stepped);
        const int loadW = remaining / 2 - kGap;
        const int folderW = remaining - loadW - kGap;
        int x = chromeX;
        loadWavetableButton->setBounds(x, chromeY, loadW, kRowHeight);
        x += loadW + kGap;
        wavetableFolderButton->setBounds(x, chromeY, folderW, kRowHeight);
        x += folderW + kGap;
        wavetablePrevButton->setBounds(x, chromeY, kStepButtonW, kRowHeight);
        x += kStepButtonW + kGap;
        wavetableNextButton->setBounds(x, chromeY, kStepButtonW, kRowHeight);
    }
    chromeY += kWavetableLoadRowStep;

    if (apply)
        wavetableNameLabel->setBounds(chromeX, chromeY, chromeW, kLabelHeight);
    chromeY += kWavetableCaptionStep;

    return besidePorts ? std::max(y, chromeY) : chromeY;
}

// ---- Where a cable ends while its knob is out of view ----
// A knob-only target folded into the More row ends at the More button, one on an unselected tab on that tab's button,
// one on an unpicked Drum Kit pad on that pad's tile (ModuleComponentParkedEnd.cpp); a knob whose jack has a gutter
// row of its own goes back to that row. A tab or pad pick glides the ends (CableEndGlide), as a More toggle does.

// A knob-only target draws no jack, so while its knob is folded into the More row a cable has no row to end on: the
// gutter slot its rank would give it belongs to the next real jack (the Key input, a second Audio row).
const juce::Component* ModuleComponent::moreRowButtonForKnobOnlyJack(int index) const {
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (mb == nullptr)
        return nullptr;
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (!target.knobOnly || mb->mapInputChannel(target.channelIndex).visibleJackIndex != index)
            continue;
        const int si = sliderIndexForModTarget(target);
        if (si >= 0 && sliders[si]->isVisible() && !(cardBody_ != nullptr && cardBody_->isFoldingAway(*sliders[si])))
            return nullptr;
        auto* button = findChildWithID("cardMoreRow");
        return button != nullptr && button->isVisible() ? button : nullptr;
    }
    return nullptr;
}

// A cable landing on a knob whose jack has a gutter row of its own (not knob-only): where that row is once the knob
// no longer shows, i.e. the drawn column with this jack added back. Null when the cable lands on no such knob.
std::optional<juce::Point<float>> ModuleComponent::foldedJackCentre(int destChannel) const {
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (mb == nullptr)
        return std::nullopt;
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (target.channelIndex != destChannel)
            continue;
        const int visible = mb->getVisibleInputPortCount();
        const int jack = mb->mapInputChannel(destChannel).visibleJackIndex;
        if (target.knobOnly || jack < 0 || jack >= visible || !isInputJackKnobBound(jack))
            return std::nullopt;
        auto drawn = drawnInputJackIndices();
        drawn.insert(std::lower_bound(drawn.begin(), drawn.end(), jack), jack);
        return gutterInputJackCentre(drawn, jack).toFloat();
    }
    return std::nullopt;
}

// The Sampler handle `target` drives, shown or not; null for any other target.
const juce::Slider* ModuleComponent::handleFor(const ModulationTarget& target) const {
    const auto* mb = dynamic_cast<const ModuleBase*>(module);
    const auto* param = mb != nullptr ? mb->parameterForModTarget(target) : nullptr;
    const int si = param != nullptr ? sliderParams.indexOf(const_cast<juce::RangedAudioParameter*>(param)) : -1;
    return si >= 0 ? dynamic_cast<const synth::ui::SampleRegionHandle*>(sliders[si]) : nullptr;
}

// The control that brings a Sampler handle back: the Mode row's Sample segment in Instrument mode, else (no sample
// yet) Load Sample. Null when it is not on the card.
juce::Component* ModuleComponent::parkedHandleControl() const {
    auto* chrome = dynamic_cast<synth::ui::SamplerChrome*>(getInstrumentChrome());
    if (chrome == nullptr)
        return nullptr;
    juce::Component* control = &chrome->getLoadSampleButton();
    if (chrome->isInstrumentMode()) {
        auto* mode = cardBody_ != nullptr
                         ? dynamic_cast<synth::ui::CardSegmentedSwitch*>(cardBody_->findWidget("playMode"))
                         : nullptr;
        control = mode != nullptr ? mode->getSegment(SamplerModule::kModeSample) : nullptr;
    }
    const bool onCard = control != nullptr && control->isVisible() &&
                        (control->getParentComponent() == this || control->getParentComponent()->isVisible());
    return onCard ? control : nullptr;
}

// The knob `target` binds, shown or not, when it sits in a tab section; null for any other target. Only a bound
// parameter is looked up (every tabbed knob has one).
const juce::Slider* ModuleComponent::tabbedKnobFor(const ModulationTarget& target) const {
    const auto* mb = dynamic_cast<const ModuleBase*>(module);
    const auto* param = mb != nullptr && cardBody_ != nullptr ? mb->parameterForModTarget(target) : nullptr;
    const int si = param != nullptr ? sliderParams.indexOf(const_cast<juce::RangedAudioParameter*>(param)) : -1;
    return si >= 0 && cardBody_->isTabbed(*sliders[si]) ? sliders[si] : nullptr;
}

// {tab button (card-local; empty when it is not on the card), strip's centre y} for the hidden `knob`; nullopt when its
// tab strip is not showing either.
std::optional<std::pair<juce::Rectangle<int>, int>> ModuleComponent::parkedTabPlaceFor(const juce::Slider& knob) const {
    const auto* strip = cardBody_->tabStripOf(knob);
    if (strip == nullptr || !strip->isVisible())
        return std::nullopt;
    if (const auto* button = cardBody_->tabButtonOf(knob); button != nullptr && button->isVisible())
        return std::pair{getLocalArea(button, button->getLocalBounds()), 0};
    return std::pair{juce::Rectangle<int>(), strip->getBounds().getCentreY()};
}

// The one start for a pick that moves cable ends at once (a tab, a Drum Kit pad): CableEndGlide records where every
// cable on this card is drawn now and glides each to wherever it lands after the pick, under the motion settings.
void ModuleComponent::glideCableEnds() {
    if (auto* memo = graph_editor_paint::CanvasMemo::of(owner))
        memo->cableEndGlide().beginMove(*this);
}

bool ModuleComponent::hasTabbedBody() const { return cardBody_ != nullptr && !cardBody_->getPlan().tabGroups.empty(); }

// The three answers a tab's or tile's shared dot needs from the card's body.
juce::String ModuleComponent::parkedName(int slot) const {
    if (slot == snapshotsSlot())
        return snapshotsCard_->button().getTitle();
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (parkedCableSlot(target.channelIndex) != slot)
            continue;
        if (const auto* knob = tabbedKnobFor(target))
            if (const auto* tab = dynamic_cast<const juce::Button*>(cardBody_->tabButtonOf(*knob)))
                return tab->getButtonText();
        if (auto* kit = dynamic_cast<DrumKitModule*>(module); kit != nullptr)
            return kit->pad(padIndexOf(target.paramId)).name;
        if (auto* chrome = dynamic_cast<synth::ui::SamplerChrome*>(getInstrumentChrome()))
            return chrome->isInstrumentMode() ? "Sample" : "Load Sample";
    }
    return {};
}

juce::Component* ModuleComponent::parkedFocusFallback(int slot) const {
    if (slot == snapshotsSlot())
        return &snapshotsCard_->button();
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (parkedCableSlot(target.channelIndex) != slot)
            continue;
        if (const auto* knob = tabbedKnobFor(target))
            return cardBody_->tabStripOf(*knob);
        if (auto* chrome = dynamic_cast<synth::ui::DrumKitChrome*>(getInstrumentChrome()))
            return &chrome->getPads().grid();
        if (handleFor(target) != nullptr)
            return parkedHandleControl();
    }
    return nullptr;
}

juce::Component* ModuleComponent::revealParkedKnob(int destChannel) {
    if (snapshotsCard_ != nullptr && snapshotsCard_->isSnapChannel(destChannel)) {
        snapshotsCard_->open(true, false);
        return snapshotsCard_->knobForChannel(destChannel);
    }
    std::vector<ModulationTarget> fresh;
    // A copy: picking the tab or pad re-reads the targets under a reference into them.
    const auto targets = modulationTargetsForPass(fresh);
    for (const auto& target : targets) {
        if (target.channelIndex != destChannel)
            continue;
        if (const auto* knob = tabbedKnobFor(target)) {
            cardBody_->showTabOf(*knob);
            return const_cast<juce::Slider*>(knob);
        }
        if (auto* chrome = dynamic_cast<synth::ui::DrumKitChrome*>(getInstrumentChrome());
            chrome != nullptr && DrumKitModule::isPadParamId(target.paramId)) {
            glideCableEnds();
            chrome->getPads().grid().pick(padIndexOf(target.paramId), false);
            return padKnobForTarget(target).slider;
        }
        // A Sampler handle is off the wave only for want of a sample or in Instrument mode: neither is a view to
        // switch, so the control its dot sits on takes the keys.
        if (handleFor(target) != nullptr)
            return parkedHandleControl();
    }
    return nullptr;
}
