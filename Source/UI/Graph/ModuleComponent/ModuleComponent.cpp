// ModuleComponent.cpp -- construction/teardown of a graph node's card, per-scope header/theme
// helpers, and the auto-UI control builder (createControls). ModuleComponent is declared in
// ModuleComponent.h; the rest of its implementation lives in the sibling ModuleComponent*.cpp
// units next to this one.
#include "ModuleComponent.h"
#include "AudioEngine/AudioEngine.h"
#include "CardKnobSlider.h"
#include "DualIOJackGlide.h"
#include "ModuleComponentEQBandRow.h"
#include "ModuleComponentHostedPluginCard.h"
#include "ModuleComponentInternal.h"
#include "ModuleComponentJackMemo.h"
#include "ModuleComponentModChip.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/ExternalMidiModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/ModSlotHost.h"
#include "Modules/ModuleBase.h"
#include "MorphShapesCard/MorphShapesCard.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "ShapedOutputRing.h"
#include "UI/Controls/FineDrag/FineDrag.h"
#include "UI/Graph/CableColour.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CanvasEdgeScroll/CanvasEdgeScrollDriver.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardHeightGlide.h"
#include "UI/Graph/CardBody/ModuleCardLayoutBinding.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Graph/ControlStyle/ControlStyleCards.h"
#include "UI/Graph/GraphEditor/CableEndGlide.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/HostedOutputs/HostedOutputsStrip.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/CardEditorKeyButton.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/Layout/ScrolledOutOfView.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/PlayheadFollower.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <cmath>

using namespace detail;

void ModuleComponent::addTestModeState(juce::DynamicObject& into) const {
    into.setProperty("selected", owner.isNodeSelected(nodeId));
    into.setProperty("outOfView", synth::ui::isScrolledOutOfView(*this)); // its displays skip their ticks
    if (freqResponseComponent != nullptr)
        freqResponseComponent->addSpectrumTestState(into);
    if (morphCard_ != nullptr) // the cursor's display-rate frames that moved it in the last second
        into.setProperty("morphCursorFramesPerSecond",
                         morphCard_->getController().getFollowPump().movedFramesPerSecond());
    // The loudest sample of the card's scope feed: 0 means it draws nothing.
    if (auto* base = dynamic_cast<ModuleBase*>(module); base != nullptr && base->getVisualBuffer() != nullptr)
        into.setProperty("visualBufferPeak", (double)base->getVisualBuffer()->peakMagnitude());
    into.setProperty("modHoverChip", synth::ui::modHoverChipShows(owner, nodeId));
    const auto chipStack =
        synth::ui::modChipStack(owner, nodeId, dynamic_cast<ModuleBase*>(module),
                                [this](const ModulationTarget& t) { return sliderIndexForModTarget(t); });
    juce::Array<juce::var> chipRows;
    for (const auto& row : chipStack.rows)
        chipRows.add(row.text);
    into.setProperty("modHoverChipRows", chipRows);
    into.setProperty("modHoverChipAlpha", ringFades_.chip().alpha());
    getShapedRing().addState(into);
    // Where each row is painted ("x,y,w,h", card coordinates), so a scenario can see the stack stays inside the card.
    juce::Array<juce::var> chipRects;
    for (const auto& r : synth::ui::modHoverChipRects(
             *this, chipStack,
             chipStack.sliderIndex < 0 ? juce::Rectangle<int>() : sliders[chipStack.sliderIndex]->getBounds()))
        chipRects.add(r.toString());
    into.setProperty("modHoverChipRects", chipRects);
    into.setProperty("moduleType", module != nullptr ? module->getName() : juce::String());
    into.setProperty("title", cardTitle());
    into.setProperty("nodeId", static_cast<int>(nodeId.uid));
    // The canvas's cable flow-dot phase and the Animations mode in force (docs/layout/animation.md#continuous-loops).
    into.setProperty("cableFlowPhase", owner.getCableFlowPhaseForTest());
    into.setProperty("animationMode", synth::ui::animationModeToString(synth::ui::animationMode()));
    // The macro the module is a member of ("" when it is in none), so a scenario can tell "inside the macro" from
    // "next to it" without reading the canvas geometry.
    // `macroPath` names every macro around it, outermost first ("Outer > Inner"), so a nested macro moving out of its
    // parent shows on the modules it holds.
    juce::String macroName;
    juce::StringArray macroPath;
    if (auto* node = owner.getAudioEngine().getGraph().getNodeForId(nodeId))
        if (const auto* macro = owner.getMacros().findByMember(node->properties["uuid"].toString())) {
            macroName = macro->name;
            for (auto id = macro->id; id.isNotEmpty(); id = owner.getMacros().parentOf(id))
                if (const auto* level = owner.getMacros().find(id))
                    macroPath.insert(0, level->name);
        }
    // The landing outline the canvas shows for this card while it is dragged ("" otherwise), as "x y w h" in canvas
    // coordinates, so a scenario can compare it with where the card lands.
    const auto& dragDrop = owner.getDragDropController();
    into.setProperty("landingOutline", dragDrop.isDragPreviewActive() && !dragDrop.getDragPreviewGhost().isEmpty()
                                           ? dragDrop.getDragPreviewGhost().toString()
                                           : juce::String());
    into.setProperty("canvasBounds", getBounds().toString());
    into.setProperty("macro", macroName);
    into.setProperty("macroPath", macroPath.joinIntoString(" > "));
    // The targets with a cable on them, so a scenario can tell a cable landed and a reopened project kept it.
    juce::StringArray cabledTargets;
    if (auto* base = dynamic_cast<ModuleBase*>(module))
        for (const auto& target : base->getModulationTargets())
            for (const auto& connection : owner.getAudioEngine().getGraph().getConnections())
                if (connection.destination.nodeID == nodeId &&
                    connection.destination.channelIndex == target.channelIndex)
                    cabledTargets.addIfNotAlreadyThere(target.name);
    into.setProperty("cabledTargets", cabledTargets.joinIntoString(", "));
    // The cards whose audio reaches this one's inputs, so a scenario can tell what a drop wired and what it left alone.
    juce::StringArray audioFrom, midiFrom;
    auto& graph = owner.getAudioEngine().getGraph();
    for (const auto& connection : graph.getConnections())
        if (connection.destination.nodeID == nodeId)
            if (auto* source = graph.getNodeForId(connection.source.nodeID))
                (connection.destination.isMIDI() ? midiFrom : audioFrom)
                    .addIfNotAlreadyThere(owner.getModuleTitle(source->nodeID, source->getProcessor()));
    audioFrom.sort(true);
    midiFrom.sort(true);
    into.setProperty("audioFrom", audioFrom.joinIntoString(", "));
    into.setProperty("midiFrom", midiFrom.joinIntoString(", "));
    // The input jacks with a cable, by the label the card shows (a Pitch jack has no modulation target to list above).
    juce::StringArray cabledInputs;
    if (auto* base = dynamic_cast<ModuleBase*>(module))
        for (const auto& connection : owner.getAudioEngine().getGraph().getConnections())
            if (connection.destination.nodeID == nodeId &&
                connection.destination.channelIndex != juce::AudioProcessorGraph::midiChannelIndex)
                cabledInputs.addIfNotAlreadyThere(base->getInputPortLabel(
                    base->mapInputChannel(connection.destination.channelIndex).visibleJackIndex));
    into.setProperty("cabledInputs", cabledInputs.joinIntoString(", "));
    // Where the first cable landing on this card ends, relative to the card ("x y", "" when none), whether it ends on
    // a knob's ring, and whether its end is gliding (a More row is folding or unfolding).
    // Every end too ("x y", then " knob" when on one), so a scenario can tell several cables apart, and the names of
    // the mod dots shown now.
    juce::String cableEnd;
    bool cableEndOnKnob = false;
    juce::StringArray cableEnds, modDots;
    for (const auto& cable : owner.buildVisibleCables())
        if (cable.destNodeId == nodeId.uid) {
            const auto end = (cable.p2 - getPosition().toFloat()).roundToInt();
            const auto text = juce::String(end.x) + " " + juce::String(end.y);
            if (cableEnds.isEmpty()) {
                cableEnd = text;
                cableEndOnKnob = cable.landsOnKnob;
            }
            cableEnds.add(text + (cable.landsOnKnob ? " knob" : ""));
        }
    for (auto* dot : modDotButtons_)
        if (dot->isVisible())
            modDots.add(dot->getTitle());
    into.setProperty("cableEnd", cableEnd);
    into.setProperty("cableEndOnKnob", cableEndOnKnob);
    into.setProperty("cableEnds", cableEnds.joinIntoString("; "));
    into.setProperty("modDots", modDots.joinIntoString("; "));
    into.setProperty("cableEndGliding", graph_editor_paint::CanvasMemo::of(owner) != nullptr &&
                                            graph_editor_paint::CanvasMemo::of(owner)->cableEndGlide().isLive());
}

juce::Point<int> ModuleComponent::getMidiPortCenter(bool isOutput) const {
    if (isMacroPortType(getType(module)))
        return {macroPortJackX(!isOutput), midiJackY(module)};
    return {synth::ui::jackCentreX(getWidth(), !isOutput), midiJackY(module)};
}

ModuleComponent::ModuleComponent(juce::AudioProcessor* m, juce::AudioProcessorGraph::NodeID nId, GraphEditor& owner,
                                 AppUndoManager* undoMgr)
    : module(m)
    , nodeId(nId)
    , owner(owner)
    , undoManager(undoMgr) {
    midiLearnableRegistry_ = std::make_unique<synth::ui::MidiLearnableRegistry>();
    moduleSerial_ = serialOf(m);

    // See the member's own comment and detachFromProcessor() for why this is captured
    // up front rather than re-derived later (by the time detachFromProcessor() runs, the node may
    // legitimately have been removed -- that's the case this flag has to tell apart from "never
    // was in a graph to begin with").
    for (auto* node : owner.getAudioEngine().getGraph().getNodes()) {
        if (node->nodeID == nodeId) {
            nodeWasInGraphAtConstruction_ = true;
            break;
        }
    }

    makeAccessibilityContainer();
    showContextMenuHook_ = [this](juce::PopupMenu& menu) { showRealContextMenu(menu); };
    // Knobs inside this card take its module family's colour (AppLookAndFeel::knobValueColour).
    getProperties().set(synth::theme::kKnobFamilyProperty, (int)synth::ui::categoryFor(getType(module)));
    synth::refreshControlStyle(owner, *this);
    if (auto* modBase = dynamic_cast<ModuleBase*>(module)) {
        if (auto* vb = modBase->getVisualBuffer()) {
            // Parametric EQ keeps its VisualBuffer for the spectrum analyser's FFT, but a scope
            // on top of that analyser is redundant clutter, so it gets no scope UI. A macro-port
            // widget enables a VisualBuffer too (for a future activity LED — none
            // of the four types draw one today), but "no body" (item 1) rules out a scope toggle
            // here as firmly as it rules out bypass/mute/delete.
            if (getType(module) != ModuleType::ExternalMidi && getType(module) != ModuleType::ParametricEQ &&
                !isMacroPortType(getType(module))) {
                scopeComponent = std::make_unique<ScopeComponent>(*vb);
                addAndMakeVisible(scopeComponent.get());

                scopeToggle = std::make_unique<synth::ui::CardIconToggle>(synth::ui::CardIconToggle::Glyph::scope,
                                                                          synth::ui::actiontext::kShowScope,
                                                                          synth::ui::actiontext::kShowScopeTip);
                scopeToggle->setComponentID("scopeToggle");
                scopeToggle->setToggleState(false, juce::dontSendNotification);
                scopeComponent->setVisible(false);
                attachBlockFade(scopeFade_, {scopeComponent.get()});
                scopeToggle->onClick = [this] { setScopeShown(scopeToggle->getToggleState()); };
                addAndMakeVisible(scopeToggle.get());
            }
        }
    }

    // The card body's views (the Threshold control) are built here, where the card always built them,
    // so the child order is unchanged; its parameter widgets follow in createControls().
    cardBody_ = synth::CardBody::createFor(*this, *module, owner.getAudioEngine().getGraph(), nodeId,
                                           synth::findModuleCardLayoutStore(owner));
    if (cardBody_ != nullptr) {
        cardBody_->createViews();
        thresholdControl = cardBody_->getThresholdView();
        // The Threshold slider is built outside createControls(), so it joins MIDI Learn here.
        if (auto* slider = thresholdControl != nullptr ? thresholdControl->getSlider() : nullptr)
            for (auto* p : module->getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
                    ranged != nullptr && ranged->getName(100) == thresholdControl->getParamName())
                    rebindMidiLearnable(*slider, ranged);
    }

    createFilterPicture(); // the Filter only

    if (auto* eqMod = dynamic_cast<ParametricEQModule*>(module)) {
        eqCurveComponent = std::make_unique<EQCurveComponent>(*eqMod);
        eqCurveComponent->setComponentID("eqCardCurve");
        eqCurveComponent->deselectOnPressOutside(*this); // a press on the card's empty area ends the band selection
        wireEqGestureCallbacks(*eqCurveComponent);
        eqCurveComponent->setShortcutManager(owner.getCardKeyboard().getShortcutManager());
        addAndMakeVisible(eqCurveComponent.get());
        eqBand_ = std::make_unique<EqBandRow>(*this, *eqMod, *eqCurveComponent);

        // The spectrum is this curve's backdrop, so it starts on (the analyser gates itself on
        // actual signal, so an idle patch still costs no repaints).
        spectrumToggle = std::make_unique<synth::ui::CardIconToggle>(synth::ui::CardIconToggle::Glyph::spectrum,
                                                                     synth::ui::actiontext::kShowSpectrum,
                                                                     synth::ui::actiontext::kShowSpectrumEqTip);
        spectrumToggle->setToggleState(eqCurveComponent->getShowSpectrum(), juce::dontSendNotification);
        spectrumToggle->onClick = [this] { setSpectrumShown(spectrumToggle->getToggleState()); };
        addAndMakeVisible(spectrumToggle.get());

        // The two icons sit over the curve's top right corner, so they paint after it.
        eqPopOutButton = std::make_unique<synth::ui::CardEditorKeyButton<synth::ui::CardIconToggle>>(
            synth::ui::CardIconToggle::Glyph::detach, "Open EQ Window", "Edit in a larger window");
        eqPopOutButton->setComponentID("eqPopOut");
        eqPopOutButton->setClickingTogglesState(false); // it opens a window; it holds no state
        eqPopOutButton->onClick = [this] { openEqWindow(); };
        addAndMakeVisible(eqPopOutButton.get());
        spectrumToggle->toFront(false);
        eqPopOutButton->toFront(false);
    }

    // On a card whose layout has a footer row (or a lane card's mode row), the chrome toggles are pills in it.
    if (cardBody_ != nullptr && cardBody_->hasFooter())
        for (auto* toggle : footerChromeToggles())
            synth::ui::setTogglePillStyle(*toggle, true);
    else if (cardBody_ != nullptr && cardBody_->hasModeRow())
        cardBody_->setModeRowChromeToggles(footerChromeToggles());

    // Attenuverter has no header at all; a macro-port widget has no header CHROME —
    // "no module header chrome and no body" — so neither gets bypass/mute/delete/Dual I/O buttons.
    if (getType(module) != ModuleType::Attenuverter && !isMacroPortType(getType(module))) {
        // MidiLearnableDrawableButton: plain juce::DrawableButton fires its click on a
        // RIGHT click too (Button::mouseDown/mouseUp have no isPopupMenu() guard), which would
        // toggle bypass/mute/Dual I/O before the addMouseListener(this) below ever sees the press.
        bypassButton = std::make_unique<detail::HeaderChipButton>("Bypass", juce::DrawableButton::ImageFitted);
        bypassButton->setClickingTogglesState(true);
        bypassButton->setTooltip("Bypass");
        addAndMakeVisible(*bypassButton);
        bypassButton->addMouseListener(this, false);

        if (findParameterByID(module, "muted") != nullptr) { // no mute parameter, no button
            muteButton = detail::makeMuteButton();
            addAndMakeVisible(*muteButton);
            muteButton->addMouseListener(this, false);
        }

        deleteButton = std::make_unique<detail::HeaderChipPlainButton>("Delete", juce::DrawableButton::ImageFitted);
        deleteButton->setTooltip("Delete module");
        deleteButton->onClick = [this] { this->owner.requestDeleteModule(this->nodeId); };
        addAndMakeVisible(*deleteButton);

        if (auto* mb = dynamic_cast<ModuleBase*>(module); mb != nullptr && mb->hasDualIOParameter()) {
            dualIOButton = std::make_unique<detail::HeaderChipButton>("Dual I/O", juce::DrawableButton::ImageFitted);
            dualIOButton->setClickingTogglesState(true);
            updateDualIOTooltip();
            addAndMakeVisible(*dualIOButton);
            dualIOButton->addMouseListener(this, false);
            // A hosted plugin shows it only while the published instance is a stereo pair (the live edge shows it).
            if (auto* hosted = dynamic_cast<synth::HostedPluginModule*>(module))
                dualIOButton->setVisible(hosted->hasStereoPairInstance());
        }
        detail::insetHeaderIcons({bypassButton.get(), muteButton.get(), deleteButton.get(), dualIOButton.get()});
    }

    createSamplerControls();
    createWavetableControls();

    setTitle(cardTitle());
    setComponentID("card:" + cardTitle()); // the stable id the test mode finds a card by; finishTitleRename keeps it
    // Buffered to image (docs/layout/rendering.md) through our own cache so a zoom can pin the raster scale. Never add
    // setBufferedToImage() on this component: JUCE asserts if a custom cache is installed (juce_Component.cpp:567).
    {
        auto cache = std::make_unique<synth::ui::ZoomFrozenCachedImage>(*this);
        // The rings move with the sound, so they draw over the picture (docs/layout/rendering.md, live layer).
        cache->setLivePainter(
            [this] { return modDropTargetChannel != -1 || !ringFades_.drawsNothing() || hasJackMarks(); },
            [this](juce::Graphics& g) {
                paintModulationRings(g, dynamic_cast<ModuleBase*>(module), synth::theme::themeOf(*this).colors.accent,
                                     true);
            });
        rasterCache = cache.get();
        setCachedComponentImage(cache.release()); // Component takes ownership
    }
    createControls();
    // ADSR only: after createControls() so the stage controls exist, and after the body built its views.
    if (getType(module) == ModuleType::ADSR)
        createEnvelopeCardControls();
    if (getType(module) == ModuleType::LFO)
        createLfoCardControls();
    createMorphShapesCard();
    if (auto* bank = dynamic_cast<ModuleBase*>(module); bank != nullptr && getType(module) == ModuleType::MacroControl)
        heightGlideForTest().jacksAt(bank->getVisibleOutputPortCount()); // the jacks fade with the count
    wireSequencerCard();
    applyHeaderButtonIcons();
    restoreCardView();           // after every panel exists and has had its first layout
    applyControlAccessibility(); // last: names every control the steps above built
    if (cardBody_ != nullptr)
        cardBody_->applyDimHints(); // after the names: a dimmed control's tooltip gains its hint
    startTimerHz(15);               // 15 FPS is plenty for activity glow / step indicator; lower CPU than 30
}

ModuleComponent::~ModuleComponent() { detachFromProcessor(); }

void ModuleComponent::detachFromProcessor() {
    stopTimer();
    setVisible(false);

    // Destroy attachments and remove our own parameter listener ONLY if the processor is still
    // alive. During undo, graph.clear() may have already freed the processor and its parameters
    // by the time this runs — if so, touching it (even just to call removeListener) is a
    // use-after-free, so we release/leak instead.
    //
    // "Still alive" means something different depending on how this card came to exist:
    //  - The normal case: this card's node WAS part of `owner`'s graph when the card was built
    //    (nodeWasInGraphAtConstruction_, captured once in the ctor — see the comment there).
    //    A later single-node removal (GraphEditor::deleteSelection / requestDeleteModule /
    //    replaceModule) frees the processor before this destructor runs, so we confirm liveness
    //    by re-checking the CURRENT graph for a node whose processor still matches `module`.
    //  - The card was built directly on a bare processor that was never added to any graph at all
    //    (never true in production — GraphEditor only ever builds a card for an existing node —
    //    but exactly what ModuleComponentKnobCoverageTests.cpp and ModuleComponentLifecycleTests.cpp
    //    do). There the graph can never have freed it out from under us, because the graph never
    //    owned it in the first place, so it is always safe to detach (treating it as "gone" would leave our listener
    //    registration dangling on the still-live processor — a heap-use-after-free on the next parameter write).
    bool processorAlive = false;
    if (module != nullptr) {
        if (!nodeWasInGraphAtConstruction_) {
            processorAlive = true;
        } else {
            for (auto* node : owner.getAudioEngine().getGraph().getNodes()) {
                if (isBoundTo(node->getProcessor())) {
                    processorAlive = true;
                    break;
                }
            }
        }
    }
    // Hosted Plugin card: leave the module's observers and unbind every hosted parameter listener FIRST,
    // while the instance is still alive (the module frees it once its node goes).
    releaseHostedPluginCard();

    // The panels' fades hold a VBlank updater on their first panel, so they go before the panels do.
    scopeFade_.reset();
    if (morphCard_ != nullptr)
        morphCard_->detach(processorAlive);
    morphCard_.reset();
    responseFade_.reset();
    lfoFade_.reset();
    // Destroy scope component first — it has its own timer reading from the module's VisualBuffer
    scopeComponent.reset();
    scopeToggle.reset();
    // The LFO wave graph holds no module reference of its own, but its onGestureStart/
    // onGestureEnd lambdas capture a SafePointer<ModuleComponent> and reach back into `module` --
    // reset alongside every other module-referencing child.
    lfoCurveEditor.reset();
    lfoGridCombo.reset();
    lfoShapesButton.reset();
    lfoToolsButton.reset();
    // The pop-out EQ editor holds the module by reference and runs its own timer, so it must be
    // torn down before the processor goes away. The dialog is self-owning; deleting it closes it.
    if (eqWindow != nullptr)
        delete eqWindow.getComponent();

    // Same for the frequency-domain views: their 30 Hz timers poll the module for parameter
    // values and FFT samples, so they must go before the module pointer is dropped.
    if (eqBand_ != nullptr)
        eqBand_->shutdown(processorAlive);
    eqBand_.reset(); // the strip and pill listen to the curve
    eqCurveComponent.reset();
    freqResponseComponent.reset();
    freqResponseToggle.reset();
    spectrumToggle.reset();
    eqPopOutButton.reset();
    openPluginEditorButton.reset();
    hostedStatusLabel.reset();
    turnPluginBackOnButton.reset();
    keyboardComponent.reset();
    // Same reasoning: the threshold control times itself and holds a reference to the module.
    thresholdControl = nullptr;
    // The envelope editor is the body's Envelope view; its gesture callbacks reach back into `module`.
    envelopeCurveEditor = nullptr;
    envelopeGraphToggle.reset();
    if (cardBody_ != nullptr)
        cardBody_->releaseViews(processorAlive);

    // Same reason: the waveform view times against the SamplerModule, so it must go before the
    // processor pointer is dropped. A processor that is already gone has its parameters freed: the chrome gives up
    // its parameter attachments instead of detaching them.
    if (instrumentChrome_ != nullptr && !processorAlive)
        instrumentChrome_->releaseBindings();
    instrumentChrome_.reset();

    // Same reason: the wavetable display holds a module reference and its own timer, and the
    // load button's onClick lambda reaches back into this component.
    wavetableDisplay.reset();
    loadWavetableButton.reset();
    wavetableChooser.reset();

    if (auto* parent = getParentComponent())
        parent->removeChildComponent(this);

    if (cardBody_ != nullptr)
        cardBody_->releaseBindings(processorAlive);
    if (processorAlive) {
        bypassAttachment.reset();
        muteAttachment.reset();
        dualIOAttachment.reset();
        octaveAttachment_.reset();
        wavetableTableAttachment.reset();
        for (auto* param : module->getParameters())
            param->removeListener(this);
    } else {
        // Processor already freed — leak attachments (and skip removeListener entirely) to avoid
        // use-after-free in ~ParameterAttachment / our own removeListener call, both of which
        // would otherwise dereference the freed processor's parameters.
        (void)bypassAttachment.release();
        (void)muteAttachment.release();
        (void)dualIOAttachment.release();
        (void)octaveAttachment_.release();
        (void)wavetableTableAttachment.release();
    }

    module = nullptr;
}
void ModuleComponent::applyHeaderButtonIcons() {
    // Headless-safe: when our themed LnF is not installed (unit tests), buttons remain blank
    // (no image set). The DrawableButton still exists and functions correctly without an image.
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr)
        return;

    // Each icon arrives tinted for its own use (IconLibrary); the chip re-inks it for every state, so the tint it was
    // given is what gets replaced. Delete keeps its red.
    const auto& colors = lf->getTheme().colors;
    const auto setChipIcon = [&](juce::DrawableButton* button, synth::theme::Icon icon, juce::Colour tint,
                                 bool keepsOwnColour) {
        if (button == nullptr)
            return;
        if (auto d = lf->getIcon(icon))
            synth::ui::setCardChipImages(*button, *d, tint, lf->getTheme(), keepsOwnColour);
    };
    using synth::theme::Icon;
    setChipIcon(bypassButton.get(), Icon::ModuleBypass, colors.textMuted, false);
    setChipIcon(muteButton.get(), Icon::ModuleMute, colors.warning, false);
    setChipIcon(deleteButton.get(), Icon::ModuleDelete, colors.error, true);
    setChipIcon(dualIOButton.get(), Icon::ModuleDualIO, colors.textMuted, false);
    if (hostedOutputs_ != nullptr) // the Outputs button wears the routing icon
        hostedOutputs_->setIcon(lf->getIcon(Icon::ModuleDualIO).get());
}

void ModuleComponent::refreshWaveformComboIcons() {
    using synth::theme::AppLookAndFeel;
    using synth::theme::Icon;

    auto* lf = dynamic_cast<AppLookAndFeel*>(&getLookAndFeel());
    // Headless / no themed LnF: nothing to refresh.
    if (lf == nullptr)
        return;

    const Icon kIcons[4] = {Icon::WaveformSine, Icon::WaveformSquare, Icon::WaveformSaw, Icon::WaveformTriangle};
    const juce::StringArray kChoices{"Sine", "Square", "Saw", "Triangle"};

    for (auto* combo : comboBoxes) {
        // Detect waveform combos by the same 4-element choice set used in createControls().
        // We probe the root menu: it must have exactly 4 items with the right IDs and text.
        const juce::PopupMenu* root = combo->getRootMenu();
        if (root == nullptr)
            continue;

        // Count items and check texts match the waveform set.
        bool isWaveform = true;
        int itemCount = 0;
        {
            juce::PopupMenu::MenuItemIterator it(*root, false);
            while (it.next()) {
                const auto& item = it.getItem();
                if (itemCount >= 4 || item.text != kChoices[itemCount]) {
                    isWaveform = false;
                    break;
                }
                ++itemCount;
            }
            if (itemCount != 4)
                isWaveform = false;
        }
        if (!isWaveform)
            continue;

        // Save the current selection BEFORE rebuilding so we can restore it.
        const int savedId = combo->getSelectedId();

        // Rebuild the root menu items with freshly tinted icon clones.
        // getRootMenu() returns a const pointer; clear via the combo's non-const accessor.
        combo->clear(juce::dontSendNotification);
        for (int i = 0; i < 4; ++i) {
            std::unique_ptr<juce::Drawable> icon = lf->getIcon(kIcons[i]); // may be nullptr in headless
            combo->getRootMenu()->addItem(i + 1, kChoices[i], true, false, std::move(icon));
        }

        // Restore selection without notifying listeners — the ComboBoxParameterAttachment
        // is NOT disturbed (it listens on parameterValueChanged, not on the combo's onChange
        // when dontSendNotification is passed), so no spurious parameter change fires.
        combo->setSelectedId(savedId, juce::dontSendNotification);
    }
}

void ModuleComponent::applyKeyboardThemeColours() {
    if (keyboardComponent == nullptr)
        return;

    using synth::theme::AppLookAndFeel;
    auto* lf = dynamic_cast<AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr)
        return;

    const auto& c = lf->getTheme().colors;
    keyboardComponent->setColour(juce::MidiKeyboardComponent::whiteNoteColourId, c.bg1);
    keyboardComponent->setColour(juce::MidiKeyboardComponent::blackNoteColourId, c.surfaceHi);
    keyboardComponent->setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, c.border);
    keyboardComponent->setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, c.accent.withAlpha(0.3f));
    keyboardComponent->setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, c.accent);
    keyboardComponent->setColour(juce::MidiKeyboardComponent::textLabelColourId, c.textPrimary);
}

void ModuleComponent::lookAndFeelChanged() {
    applyHeaderButtonIcons();
    refreshWaveformComboIcons();
    applyKeyboardThemeColours();
    if (hostedStatusLabel != nullptr)
        hostedStatusLabel->setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
}

void ModuleComponent::timerCallback() {
    if (module == nullptr)
        return;

    // An async plugin load can flip hasInstance() at any moment, well after the button was built —
    // polled at the card's existing 15 Hz rate rather than adding a second timer.
    if (openPluginEditorButton != nullptr) {
        if (auto* hostedPlugin = dynamic_cast<synth::HostedPluginModule*>(module))
            openPluginEditorButton->setEnabled(hostedPlugin->hasInstance());
        refreshHostedLoadStatus();
    }

    if (auto* modBase = dynamic_cast<ModuleBase*>(module)) {
        if (auto* vb = modBase->getVisualBuffer()) {
            if (rmsReadBuffer.empty())
                rmsReadBuffer.resize(vb->getSize(), 0.0f);
            vb->copyTo(rmsReadBuffer);
            float sum = 0.0f;
            for (float s : rmsReadBuffer)
                sum += s * s;
            cachedRMS = std::sqrt(sum / (float)rmsReadBuffer.size());
        }
    }

    // Envelope playhead: reuses this existing gated 15 Hz tick rather than a new Timer (see
    // docs/layout/rendering.md) — self-guards on type/visibility, and setPlayhead
    // itself no-ops when the (segment, progress) pair is unchanged, so an idle or collapsed card
    // costs nothing beyond the guard check.
    updateEnvelopePlayhead();
    pollSequencerCard();
    // Reverse-sync the LFO wave graph from an undo/redo or preset load this card didn't
    // itself just write (writeLfoWaveFromCurve/applyLfoWavePreset/applyLfoWaveTool already keep
    // lfoLastSeenWaveGeneration current for their OWN writes), then poll the playhead -- same
    // gated 15 Hz tick as everything else here.
    if (auto* lfo = dynamic_cast<LFOModule*>(module)) {
        if (!lfoCurveGestureActive && lfo->getCustomWaveGeneration() != lfoLastSeenWaveGeneration)
            syncLfoCurveFromModule();
    }
    updateLfoWavePlayhead();
    // A Macros knob renamed or re-curved by an undo, a redo or a load this card did not make itself.
    if (cardBody_ != nullptr && cardBody_->pollMacros())
        repaint();
    if (morphCard_ != nullptr)
        morphCard_->poll();
    if (instrumentChrome_ != nullptr)
        instrumentChrome_->poll();

    // Gate repaint: only invalidate the buffered image when something has visually changed, and then only
    // the part that changed. A whole-card repaint re-rasters every child (text layout, knobs, pads) into the
    // card's cache; a kick drum crossing the RMS threshold, or a modulated knob, did that on every tick of a
    // playing song and made the Drum Kit and Filter cards flicker
    // (docs/layout/rendering.md#gated-timers-not-free-running-ones). Idle modules (no signal, no modulation) produce no
    // repaint, so the parent content.repaint() from GraphEditor composites the cached image cheaply.

    // 1. The activity LED: only it reads the level, and only its drawn state (shown, alpha) matters. A loud signal
    //    pins the alpha at 1 and a quiet one at 0.3, so a level that moves without changing the dot repaints nothing.
    {
        const auto* bypassable = dynamic_cast<ModuleBase*>(module);
        const auto led = detail::activityLedState(cachedRMS, bypassable != nullptr && bypassable->isBypassed());
        if (!synth::ui::isScrolledOutOfView(*this) &&
            detail::activityLedNeedsRepaint({lastPaintedLedAlpha_ > 0.0f, lastPaintedLedAlpha_}, led)) {
            lastPaintedLedAlpha_ = led.shown ? led.alpha : 0.0f;
            repaint(detail::activityLedArea());
        }
    }

    // 2. Active modulation targeting this module (Serum mod rings): the driven controls only. A knob's ring
    //    fades in with its first modulation and out with its last (ModRingFades), so the fades follow the
    //    routings on this same tick; a ring whose amount changed under a still source repaints too. While a modulation
    //    moves, ModRingPump steps the rings at display rate too.
    tickModulationRings();

    // NOTE: a visible animated child (scope/freqResponse/eqCurve) is intentionally not a repaint reason here.
    // FrequencyResponseComponent, EQCurveComponent and ScopeComponent manage their own repaints via their own
    // timers and only invalidate when their data changes.

    // MIDI-mapped badges (ONE query per module, repainting only on an actual change --
    // see refreshMidiLearnBadges' own comment) and, while a control on THIS card is armed, its
    // breathing outline -- confined to that control's own bounds, never the whole card, and
    // bounded overall by RemoteEngine's 10 s learn timeout, not by this tick. This repaint is what
    // makes the outline's alpha (computed from wall time on every paint(), see
    // synth::ui::midilearn::paintMidiLearnArmedOutline) actually animate; without a repaint the
    // outline would freeze at whatever alpha its first paint landed on.
    // midiLearnArmedRepaintCount_ (getMidiLearnArmedRepaintCountForTest()) proves it fires on every
    // tick.
    refreshMidiLearnBadges();
    refreshAutomatedMarkers();
    if (midiLearnArmedParamId_.isNotEmpty()) {
        for (const auto& e : midiLearnableRegistry_->entries()) {
            if (e.param != nullptr && e.paramId == midiLearnArmedParamId_) {
                repaint(getLocalArea(e.component, e.component->getLocalBounds()).expanded(2));
                ++midiLearnArmedRepaintCount_;
                break;
            }
        }
    }
}

// External MIDI's device + channel combos, extracted out of createControls to keep that
// function under its own line-count ratchet. Neither combo is ComboBoxParameterAttachment-driven
// (the device name and channel index are plain module state, not AudioParameters).
void ModuleComponent::createExternalMidiControls(ExternalMidiModule* extMidi) {
    auto* deviceCombo = adoptBespokeWidget(new juce::ComboBox("Device"));
    comboBoxes.add(deviceCombo);
    deviceCombo->addItem("None", 1);
    int i = 2;
    auto devices = juce::MidiInput::getAvailableDevices();
    for (auto& info : devices) {
        deviceCombo->addItem(info.name, i++);
    }
    deviceCombo->setSelectedId(1, juce::dontSendNotification);
    comboParams.add(nullptr); // not ComboBoxParameterAttachment-driven — see the header

    deviceCombo->onChange = [extMidi, deviceCombo, devices, this]() {
        int selectedId = deviceCombo->getSelectedId();
        if (selectedId > 1) {
            juce::String deviceName = devices[selectedId - 2].name;
            owner.getAudioEngine().ensureMidiDeviceOpen(deviceName);
            extMidi->setMidiDeviceName(deviceName);
        } else {
            extMidi->setMidiDeviceName("External MIDI");
        }
    };

    addAndMakeVisible(deviceCombo);
    comboLabels.add(adoptBespokeWidget(new juce::Label("Device", "Device")));
    addAndMakeVisible(comboLabels.getLast());

    auto* channelCombo = adoptBespokeWidget(new juce::ComboBox("Channel"));
    comboBoxes.add(channelCombo);
    channelCombo->addItem("All", 1);
    for (int c = 1; c <= 16; ++c) {
        channelCombo->addItem("Channel " + juce::String(c), c + 1);
    }
    channelCombo->setSelectedId(1, juce::dontSendNotification);
    comboParams.add(nullptr); // not ComboBoxParameterAttachment-driven — see the header

    channelCombo->onChange = [extMidi, channelCombo]() {
        int selectedId = channelCombo->getSelectedId();
        // selectedId 1 -> param 0 (All)
        // selectedId 2 -> param 1 (Channel 1)
        // selectedId 17 -> param 16 (Channel 16)
        auto* param = dynamic_cast<juce::AudioParameterInt*>(findParameterByID(extMidi, "channel"));
        if (param != nullptr) {
            // If ID is 1, we set 0 (All).
            // If ID is 2, we set 1 (Ch1).
            param->setValueNotifyingHost(param->convertTo0to1(selectedId - 1));
        }
    };

    addAndMakeVisible(channelCombo);
    comboLabels.add(adoptBespokeWidget(new juce::Label("Channel", "Channel")));
    addAndMakeVisible(comboLabels.getLast());
}

void ModuleComponent::createControls() {
    // Auto-UI
    if (auto* midiKeyboard = dynamic_cast<MidiKeyboardModule*>(module)) {
        keyboardComponent = std::make_unique<juce::MidiKeyboardComponent>(
            midiKeyboard->getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard);

        applyKeyboardThemeColours();
        keyboardComponent->setWantsKeyboardFocus(true);
        addAndMakeVisible(keyboardComponent.get());
        createMidiKeyboardOctaveRow();
    } else if (auto* extMidi = dynamic_cast<ExternalMidiModule*>(module)) {
        createExternalMidiControls(extMidi);
    } else if (auto* hostedPlugin = dynamic_cast<synth::HostedPluginModule*>(module)) {
        createHostedPluginControls(*hostedPlugin);
    } else if (cardBody_ != nullptr) {
        cardBody_->createParameterWidgets();
    }

    if (bypassButton) {
        for (auto* param : module->getParameters()) {
            if (auto* boolParam = dynamic_cast<juce::AudioParameterBool*>(param)) {
                if (boolParam->paramID == "bypassed") {
                    bypassAttachment =
                        std::make_unique<juce::ButtonParameterAttachment>(*boolParam, *bypassButton, nullptr);
                    registerMidiLearnable(*bypassButton, boolParam);
                } else if (boolParam->paramID == "muted" && muteButton) {
                    muteAttachment =
                        std::make_unique<juce::ButtonParameterAttachment>(*boolParam, *muteButton, nullptr);
                    registerMidiLearnable(*muteButton, boolParam);
                } else if (boolParam->paramID == "dualIO" && dualIOButton) {
                    dualIOAttachment =
                        std::make_unique<juce::ButtonParameterAttachment>(*boolParam, *dualIOButton, nullptr);
                    registerMidiLearnable(*dualIOButton, boolParam);
                }
            }
        }

        // Wire repaint into the header-button onClick lambdas.
        // onClick runs on the message thread, so a direct repaint() is safe.
        // The faded/active visual updates at once even with no undoManager (the
        // parameterValueChanged listener path is only registered when there is one).
        for (auto* button : {bypassButton.get(), muteButton.get()})
            if (button != nullptr)
                button->onClick = [this] { repaint(); };
    }

    // Register as parameter listener for undo tracking AND for bypass/mute repaint.
    // Always register all params so parameterValueChanged fires for bypass/mute changes
    // even when undoManager is null (e.g. during tests or early construction).
    for (auto* param : module->getParameters())
        param->addListener(this);

    captureLogicalPortMaps();

    // Auto-resize
    updateLayout();
}

// The first live AttenuverterChain routing landing on `param`'s knob, in
// getCachedModDisplayInfo() order (several routings on one knob all target the same first one --
// docs/modules/modulation.md#drag-to-knob-modulation). An invalid NodeID means either `param` isn't
// a modulation target at all, or it is but nothing is currently routed to it through an
// attenuverter (a DirectCV/PolyBus routing has none to adjust).
// Shared by firstAttenuverterForChannel's callers and the knob-hover -> cable-hover wiring in
// wireCardControlGestures, so the two can never resolve a different channel for the same
// param.
int ModuleComponent::destChannelForBoundParam(juce::RangedAudioParameter* param) const {
    auto* mod = dynamic_cast<ModuleBase*>(module);
    if (mod == nullptr || param == nullptr)
        return -1;
    for (const auto& t : mod->getModulationTargets())
        if (mod->parameterForModTarget(t) == param)
            return t.channelIndex;
    return -1;
}

// A hosted plugin knob has no RangedAudioParameter (the card keeps a null one for it); it is bound by the parameter
// id in its componentID, and its channel is the modulation slot that parameter holds, if any.
int ModuleComponent::destChannelForKnob(juce::RangedAudioParameter* param, const juce::Component& knob) const {
    if (param != nullptr)
        return destChannelForBoundParam(param);
    const auto id = knob.getComponentID();
    if (auto* hosted = dynamic_cast<synth::HostedPluginModule*>(module);
        hosted != nullptr && id.startsWith("hostedKnob:"))
        return hosted->modChannelForParam(id.fromFirstOccurrenceOf(":", false, false));
    // A Drum Kit pad knob drives whichever pad is picked: its registry entry names that pad's parameter now.
    if (auto* slots = dynamic_cast<synth::ModSlotHost*>(module))
        for (const auto& entry : midiLearnableRegistry_->entries())
            if (entry.component == &knob && !entry.hosted)
                return slots->modChannelForParam(entry.paramId);
    return -1;
}

juce::AudioProcessorGraph::NodeID ModuleComponent::firstAttenuverterForChannel(int destChannel) const {
    if (destChannel < 0)
        return {};

    for (const auto& info : owner.getCachedModDisplayInfo()) {
        if (info.destNodeID == nodeId && info.destChannelIndex == destChannel && info.attenuverterNodeID.uid != 0)
            return info.attenuverterNodeID;
    }
    return {};
}

// CardKnobSlider::onModAmountGesture: phase 0 (down) captures undo and remembers which
// attenuverter this gesture targets (recomputed fresh, not reused across gestures, in case the
// routing changed since the last drag); phase 1 (drag) adjusts it by the same per-event Y delta
// the cable midpoint knob has always used; phase 2 (up) commits the undo snapshot. The knob's own
// juce::Slider value is never touched here -- CardKnobSlider only forwards to Slider when this
// function is NOT what claimed the gesture.
void ModuleComponent::handleModAmountGesture(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                             const juce::MouseEvent& e, int phase) {
    if (phase == 0) {
        modAmountGestureAttenuverterId_ = firstAttenuverterForChannel(destChannelForKnob(param, knob));
        modAmountGestureLastPos_ = e.getPosition();
        if (undoManager != nullptr && modAmountGestureAttenuverterId_.uid != 0)
            modAmountUndo_ = undoManager->beginGesture(owner.getAudioEngine().getGraph());
        return;
    }
    if (modAmountGestureAttenuverterId_.uid == 0)
        return;
    if (phase == 1) {
        const float delta =
            (e.getPosition().y - modAmountGestureLastPos_.y) * -0.01f * (float)synth::ui::FineDrag::rateFor(e.mods);
        modAmountGestureLastPos_ = e.getPosition();
        owner.adjustModAmount(modAmountGestureAttenuverterId_, delta);
        return;
    }
    if (undoManager != nullptr) // phase 2
        undoManager->endGesture(owner.getAudioEngine().getGraph(), modAmountUndo_);
    modAmountGestureAttenuverterId_ = {};
}

// True when a click on `param`'s knob lands within a few px of the landing dot GraphEditorCables.cpp
// paints there -- never inside the ring's own annulus, which wantsModAmountGestureFor above already
// claimed first. `knob`'s LOCAL bounds are used (same as wantsModAmountGestureFor) -- `e.position`
// arrives in that same local frame, so the landing point must be computed from them too, NOT from
// getModTargetKnobAnchor (which is CARD-local). The mod dot (wantsModDotGestureFor) and the cable
// pickup share this hit zone; which one a press starts is decided by the order they are asked in.
bool ModuleComponent::pressIsOnLandingDot(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                          const juce::MouseEvent& e) const {
    if (destChannelForKnob(param, knob) < 0)
        return false;
    // The dot is only 7px across; a pixel-perfect target is unfriendly, more so on a zoomed-out canvas.
    const float scale = hitToleranceScale();
    const float kPickupHitPad = 4.0f * scale;
    const float dotReach = kKnobLandingDotDiameter * 0.5f * scale + kPickupHitPad;
    if (const auto* fader = dynamic_cast<const synth::ui::CardFader*>(&knob))
        return fader->landingPoint(kKnobLandingDotDiameter).getDistanceFrom(e.position) <= dotReach;
    const auto bounds = knob.getLocalBounds().toFloat();
    const float ringRadius = modRingRadiusFor(bounds);
    if (ringRadius <= 0.0f)
        return false;
    const auto centre = modRingCentreFor(knob, bounds);
    const float landingRadius = ringRadius + knobLandingRadiusOffset();
    const auto anchor = modRingPointForNorm(centre, landingRadius, 0.0f);

    // The pad stays comfortably clear of the ring annulus (see knobLandingRadiusOffset's push-out
    // math): the dot sits well beyond the ring, so it never reaches back into the ring's +-5px zone.
    return anchor.getDistanceFrom(e.position) <= dotReach;
}

// Claims a click on the dot when this knob's CV jack is knob-bound (hidden -- getPortForPoint can no
// longer offer this parameter's jack as a pickup point, whether or not a cable currently lands here,
// exactly like a real, empty gutter jack still accepts a click to START a drag). Asked AFTER the
// mod-dot gesture, so it only sees a press the dot did not take: Cmd-press, or a dot with no
// attenuverter routing (nothing to adjust).
bool ModuleComponent::wantsCablePickupGestureFor(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                                 const juce::MouseEvent& e) const {
    return pressIsOnLandingDot(param, knob, e);
}

// CardKnobSlider::onCablePickupGesture: forwards straight into the SAME connection-drag machinery
// a click on a real (visible) input jack starts -- GraphEditor::beginConnectionDrag/dragConnection/
// endConnectionDrag, as an INPUT drag (dragSourceIsInput = true), keyed by the target's VISIBLE
// jack index (mapInputChannel, matching what routing.destVisibleJack/getPortForPoint speak in
// everywhere else). Whatever disconnect-and-redrag behaviour that machinery already gives a real
// input jack, this knob now gets for free, unchanged.
void ModuleComponent::handleCablePickupGesture(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                               const juce::MouseEvent& e, int phase) {
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (mb == nullptr)
        return;
    if (phase == 0) {
        const int destChannel = destChannelForKnob(param, knob);
        if (destChannel < 0)
            return;
        const int visibleJack = mb->mapInputChannel(destChannel).visibleJackIndex;
        owner.beginConnectionDrag(this, visibleJack, /*isInput*/ true, /*isMidi*/ false, e.getScreenPosition());
        return;
    }
    if (phase == 1) {
        owner.getEdgeScroll().notePointer(e);
        owner.dragConnection(e.getScreenPosition());
        return;
    }
    owner.endConnectionDrag(e.getScreenPosition()); // phase 2
}

// The one wiring for every continuous card control (knob, large knob, fader): the gestures live in
// CardControlGestures, the hit zones in wantsModAmountGestureFor/wantsCablePickupGestureFor above.
void ModuleComponent::wireCardControlGestures(juce::Slider& knob, synth::ui::CardControlGestures& gestures,
                                              juce::RangedAudioParameter* param) {
    gestures.refusesEdit = [this] { return owner.getLoadReveal().refuseEdit(); };
    gestures.wantsModAmountGesture = [this, param, &knob](const juce::MouseEvent& e) {
        return wantsModAmountGestureFor(param, knob, e);
    };
    gestures.onModAmountGesture = [this, param, &knob](const juce::MouseEvent& e, int phase) {
        handleModAmountGesture(param, knob, e, phase);
    };
    // Knob-hover -> cable-hover, the reverse direction of the cable-hover -> ring-highlight
    // wiring in GraphEditorCanvas.cpp's mouseMove. Only correlates while a live AttenuverterChain
    // routing actually lands here (same gate wantsModAmountGestureFor uses) -- a DirectCV/PolyBus
    // target has no cable re-anchored onto it to highlight.
    gestures.onHoverChanged = [this, param, &knob](bool entered) {
        const int destChannel = destChannelForKnob(param, knob);
        if (!entered || firstAttenuverterForChannel(destChannel).uid == 0) {
            owner.setHoveredModTarget(std::nullopt);
            return;
        }
        if (destChannel < 0)
            return;
        owner.setHoveredModTarget(GraphEditor::HoveredModTarget{nodeId, destChannel});
    };

    // This knob's own CV jack is hidden when it's a bound modulation target (see
    // isInputJackKnobBound) -- a click near where the cable lands (getModTargetKnobAnchor, just
    // outside the ring, never inside its annulus, so this never fights wantsModAmountGestureFor
    // above) is the only way left to pick the cable back up. `&knob` is safe the same way it is
    // above: the lambda only ever runs while `knob` is alive, from `knob`'s own mouseDown.
    wireModDotGesture(knob, gestures, param);
    gestures.wantsCablePickupGesture = [this, param, &knob](const juce::MouseEvent& e) {
        return wantsCablePickupGestureFor(param, knob, e);
    };
    gestures.onCablePickupGesture = [this, param, &knob](const juce::MouseEvent& e, int phase) {
        handleCablePickupGesture(param, knob, e, phase);
    };
}

void ModuleComponent::setRasterFrozen(bool frozen) {
    // A docked macro-port widget is never pinned: its name alpha follows the zoom, so it must repaint live
    // instead of resampling a stale image until the gesture settles.
    if (frozen && module != nullptr && isMacroPortType(getType(module)))
        return;
    if (rasterCache != nullptr)
        rasterCache->setFrozen(frozen);
}

bool ModuleComponent::isRasterFrozen() const noexcept { return rasterCache != nullptr && rasterCache->isFrozen(); }

// Defined here, where CardKnobSlider is already included, so the band row unit stays out of its header's reach.
juce::Slider* ModuleComponent::EqBandRow::newKnob() {
    return card_.adoptBespokeWidget(new synth::ui::CardKnobSlider());
}

void ModuleComponent::EqBandRow::wireKnobGestures(juce::Slider& knob, juce::RangedAudioParameter* param) {
    if (auto* gestures = dynamic_cast<synth::ui::CardControlGestures*>(&knob))
        card_.wireCardControlGestures(knob, *gestures, param);
}
