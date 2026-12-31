// ModuleComponentPaint.cpp -- the card's paint() (ports,
// activity LED, output-card identity treatment, modulation rings), the macro-port docked widget's
// own paint, port-geometry/hit-testing (getPortCenter/getPortForPoint and friends), and resized()'s
// per-module-type dispatch. ModuleComponent is declared in ModuleComponent.h; the rest of its
// implementation lives in the sibling ModuleComponent*.cpp units next to this one.
#include "AudioEngine/AudioEngine.h"
#include "CardPanelPicture.h"
#include "DualIOJackGlide.h"
#include "ModuleComponent.h"
#include "ModuleComponentEQBandRow.h"
#include "ModuleComponentInternal.h"
#include "Modules/ModuleBase.h"
#include "Modules/OscillatorModule.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "MorphShapesCard/MorphShapesCard.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "PolarityJackMark.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardHeightGlide.h"
#include "UI/Graph/CardBody/PolarityMarks.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/HostedOutputs/HostedOutputsStrip.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ZoomFrozenCachedImage.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <limits>

using namespace detail;

namespace {

// The controls a modulation target lands on: every rotary knob and a card fader. Any other linear
// slider (a sequencer gate, the Threshold view's) is not addressed this way.
bool showsModulation(const juce::Slider& slider) {
    return slider.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag ||
           dynamic_cast<const synth::ui::CardFader*>(&slider) != nullptr ||
           dynamic_cast<const synth::ui::SampleRegionHandle*>(&slider) != nullptr;
}

} // namespace

bool ModuleComponent::setPortColourPreview(juce::Colour c) {
    if (portColourPreview_ && *portColourPreview_ == c)
        return false;
    portColourPreview_ = c;
    return true;
}

bool ModuleComponent::clearPortColourPreview() {
    if (!portColourPreview_.has_value())
        return false;
    portColourPreview_.reset();
    return true;
}

namespace {
// The fade of the output jacks: a multi-output plugin's strip, or a Macros bank's Controllers count (MacroJackFade).
int outputGhostJacks(const synth::ui::HostedOutputsStrip* strip, const synth::MacroJackFade* fade) {
    return strip != nullptr ? strip->ghostJackCount() : (fade != nullptr ? fade->ghostCount() : 0);
}
float outputJackAlpha(const synth::ui::HostedOutputsStrip* strip, const synth::MacroJackFade* fade, int jack) {
    return strip != nullptr ? strip->jackAlpha(jack) : (fade != nullptr ? fade->jackAlpha(jack) : 1.0f);
}
// How far output `channel`'s bipolar sign shows (PolarityMarks; 0 on a card without a switchable output).
float polarityMarkOf(const synth::CardBody* body, int channel) {
    const auto* marks = body != nullptr ? body->polarityMarks() : nullptr;
    return marks != nullptr ? marks->mark(channel) : 0.0f;
}
// A Right that plays what Left plays (Audio Output, or a Dual I/O module with only Left cabled) reads "... (follows
// L)", dimmed, so an empty right jack never looks like a broken patch.
bool rightJackFollowsLeft(juce::AudioProcessor* module, const AudioEngine& engine, int jack) {
    if (const auto* mb = dynamic_cast<ModuleBase*>(module))
        return detail::rightInputFollowsLeft(*mb, jack);
    return jack == 1 && isAudioOutputIONode(module) && engine.isOutputRightNormalledFromLeft();
}
} // namespace

void ModuleComponent::paint(juce::Graphics& g) {
    if (module == nullptr)
        return;

    if (getType(module) == ModuleType::Attenuverter) {
        return; // Transparent background, no ports, no header
    }

    if (isMacroPortType(getType(module))) {
        paintMacroPortWidget(g);
        return; // compact docked widget — no header, no generic port loop, no body
    }

    auto* mod = dynamic_cast<ModuleBase*>(module);
    bool isBypassed = mod && mod->isBypassed();
    const JackLayoutPass jackLayoutPass; // every drawn jack's place is worked out once for this paint

    // Null in the headless tests that install no look and feel: they get the plain fill below.
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());

    // Multi-select state: the theme owns the selected treatment (accent border + glow); this supplies the flag.
    const bool isSelected = owner.isNodeSelected(nodeId);

    if (lf != nullptr) {
        // Single owner of card treatment: shadow, body fill, border, header band and title all come from the
        // active theme. The panel comes from a picture shared by cards of the same size and state; the title is live.
        synth::ui::CardPanelPicture::draw(g, *lf, getLocalBounds().getBottomRight(), kHeaderHeight, isSelected,
                                          isBypassed);
        lf->drawModulePanelTitle(g,
                                 synth::ui::SnapshotsCard::titleArea(snapshotsCard_.get(), getLocalBounds().toFloat()),
                                 kHeaderHeight, cardTitle(), isSelected, isBypassed);
    } else {
        // Fallback path (no themed LnF): plain fill + simple header so tests render without crashing.
        g.fillAll(findColour(juce::ResizableWindow::backgroundColourId));
        g.setColour(isSelected ? juce::Colours::aqua : juce::Colours::black);
        g.drawRect(getLocalBounds(), 2);
        g.setColour(juce::Colours::darkgrey);
        g.fillRect(0, 0, getWidth(), kHeaderHeight);
        g.setColour(juce::Colours::white);
        g.drawText(cardTitle(), 0, 0, getWidth(), kHeaderHeight, juce::Justification::centred, true);
    }

    if (cardBody_ != nullptr)
        cardBody_->paintMoreHighlight(g);

    // Drop-target highlight while an audio file hovers over a Sampler.
    if (fileDragHighlight) {
        auto dropColour = (lf != nullptr) ? lf->getTheme().colors.accent : juce::Colours::yellow;
        g.setColour(dropColour.withAlpha(0.12f));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 24.0f);
        g.setColour(dropColour);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 24.0f, 2.0f);
        if (instrumentChrome_ != nullptr)
            instrumentChrome_->paintDropHint(g, getLocalBounds());
    } else if (morphCard_ != nullptr && morphCard_->isShapeDropOver()) {
        morphCard_->paintShapeDropHint(g, synth::ui::cardBodyRect(getLocalBounds().toFloat()));
    } else if (isShowingSoundOutline()) {
        // A sound is being dragged and this card would take it: a faint outline until the pointer is over it.
        const auto& theme = synth::theme::themeOf(*this);
        g.setColour(theme.colors.accent.withAlpha(0.35f));
        g.drawRoundedRectangle(synth::ui::cardBodyRect(getLocalBounds().toFloat()), theme.metrics.cornerRadius,
                               theme.metrics.borderWidth);
    }

    // Activity LED in header — recolored to the theme's success token when available.
    if (const auto led = detail::activityLedState(cachedRMS, isBypassed); led.shown) {
        auto ledColour = (lf != nullptr) ? lf->getTheme().colors.success : juce::Colours::limegreen;
        g.setColour(ledColour.withAlpha(led.alpha));
        g.fillEllipse(6.0f, 8.0f, 8.0f, 8.0f);
    }

    // Output-card identity treatment (user request: "a better way to represent the output module
    // and its destinations"). Audio Output is a bare juce::AudioGraphIOProcessor and otherwise
    // renders through the exact same generic path as every card above — this is the one additive
    // block that gives it its own identity. The glyph reuses the activity LED's slot: Audio Output
    // is never a ModuleBase, so it never has a VisualBuffer and cachedRMS above stays 0.0f forever
    // for this card, leaving that slot permanently dark otherwise. The destination line is pushed
    // in by GraphEditor::refreshOutputDeviceInfo (MainComponent -> GraphEditor -> here) whenever
    // AudioEngine's device state changes; an empty string (no device open yet, headless build, or
    // Hosted mode with nothing to report) means "draw no line" rather than an empty one.
    if (isAudioOutputIONode(module)) {
        if (lf != nullptr) {
            if (auto ioIcon = lf->getIcon(synth::theme::Icon::CatIO)) {
                // Owned clone (not peekIcon's shared view): retinted below to the TITLE's colour,
                // not the library sidebar's fixed textMuted, so glyph + title read as one lockup —
                // this must never touch the shared IconLibrary cache other cards/rows also read.
                const auto& c = lf->getTheme().colors;
                const auto titleColour = isSelected ? c.accent : (isBypassed ? c.textDisabled : c.textPrimary);
                ioIcon->replaceColour(c.textMuted, titleColour); // c.textMuted is retintIcons()'s baked-in tint
                ioIcon->drawWithin(g, outputCardIconBoundsForTest(*lf), juce::RectanglePlacement::centred, 1.0f);
            }
        }
        if (outputDeviceInfoText.isNotEmpty()) {
            auto mutedColour = (lf != nullptr) ? lf->getTheme().colors.textMuted : juce::Colours::grey;
            g.setColour(mutedColour);
            g.setFont(juce::Font(juce::FontOptions((lf != nullptr) ? lf->getTheme().type.micro : 9.0f)));
            g.drawFittedText(outputDeviceInfoText, kContentMargin, 27, getWidth() - kContentMargin * 2, 14,
                             juce::Justification::centredLeft, 1);
        }
    }

    // --- PORTS ---
    // Theme-derived jack/label colors (guarded: headless tests have no themed LnF).
    // Audio-signal jacks (MIDI in/out) -> audioWire; mod-capable input/output jacks -> accent;
    // port labels -> textMuted. Geometry is unchanged.
    juce::Colour jackAccentColour = (lf != nullptr) ? lf->getTheme().colors.accent : juce::Colours::yellow;
    juce::Colour audioJackColour = (lf != nullptr) ? lf->getTheme().colors.audioWire : juce::Colours::white;
    juce::Colour labelColour = (lf != nullptr) ? lf->getTheme().colors.textMuted : juce::Colours::white;

    int numOuts = module->getTotalNumOutputChannels();
    if (auto* mb = dynamic_cast<ModuleBase*>(module)) {
        numOuts = mb->getVisibleOutputPortCount();
    }
    bool midiOutDrawn = false; // Reintroduced
                               // MIDI Output (Top Right if produces midi)
    if (module->producesMidi()) {
        g.setColour(audioJackColour);
        auto p = getMidiPortCenter(true);
        g.fillEllipse(p.x - 5, p.y - 5, 10, 10);
        g.setColour(labelColour);
        g.drawText("Midi Out", midiOutLabelBounds(p), juce::Justification::right, false);
    }
    // MIDI Input (Top Left if accepts midi components)
    if (module->acceptsMidi()) {
        g.setColour(audioJackColour);
        auto p = getMidiPortCenter(false);
        g.fillEllipse(p.x - 5, p.y - 5, 10, 10);
        g.setColour(labelColour);
        g.drawText("Midi In", p.x + 5 + synth::ui::kJackLabelGap, p.y - 5, 60, 10, juce::Justification::left, false);
    }

    // Inputs -- a knob-bound jack (isInputJackKnobBound) draws no gutter dot/label at all;
    // its cable lands on the knob's own ring instead (see the landing-dot paint in
    // GraphEditorCables.cpp's paintOverChildren). drawnInputJackIndices() is the single list of
    // which raw indices remain.
    auto* dg = DualIOJackGlide::forPainting(*this); // remembers the jacks drawn, so a Dual I/O change glides from them
    std::vector<DualIOJackGlide::Drawn> drawnJacks;
    for (int i : drawnInputJackIndices()) {
        auto p = DualIOJackGlide::drawnPort(*this, i, true);
        g.setColour(jackAccentColour.withMultipliedAlpha(dg != nullptr ? dg->jackAlpha(i, true) : 1.0f));
        g.fillEllipse(p.x - 5, p.y - 5, 10, 10);

        const auto* moduleBase = dynamic_cast<ModuleBase*>(module);
        const bool followsLeft = rightJackFollowsLeft(module, owner.getAudioEngine(), i);
        const auto label = inputJackLabel(module, i, followsLeft);
        g.setColour(labelColour.withMultipliedAlpha((dg != nullptr ? dg->labelAlpha(i, true) : 1.0f) *
                                                    (followsLeft ? 0.6f : 1.0f)));
        auto labelBounds = synth::ui::jackLabelBounds(p, true);
        if (followsLeft)
            labelBounds.setRight(juce::jmax(labelBounds.getRight(), getWidth() - 16));
        g.drawText(label, labelBounds, juce::Justification::left, false);
        // The glide follows the jack's own name; the "follows L" note is not part of it.
        drawnJacks.push_back({i, p.toFloat(), moduleBase != nullptr ? moduleBase->getInputPortLabel(i) : label});
    }
    if (dg != nullptr)
        dg->noteDrawn(true, std::exchange(drawnJacks, {}));

    // Outputs
    // Only draw audio outputs if MIDI out hasn't been drawn in the same general area (to prevent overlap)
    // For now, we assume MIDI out takes the "first" audio output slot.
    // A more robust solution would involve explicit port mapping.
    int audioOutStartIndex = midiOutDrawn ? 1 : 0;
    // Aux jacks of a multi-output plugin and a Macros bank's jacks fade, ghosts drawn past the model's own.
    auto* macroFade = heightGlide_ != nullptr ? heightGlide_->jacks() : nullptr;
    const int ghosts = outputGhostJacks(hostedOutputs_.get(), macroFade);
    for (int i = audioOutStartIndex; i < numOuts + ghosts + audioOutStartIndex;
         ++i) { // Adjust index for display if midi out is present
        float jackAlpha = outputJackAlpha(hostedOutputs_.get(), macroFade, i);
        if (jackAlpha <= 0.0f)
            continue;
        auto p = DualIOJackGlide::drawnPort(*this, i, false);
        g.setColour(jackAccentColour.withMultipliedAlpha(jackAlpha));
        g.fillEllipse(p.x - 5, p.y - 5, 10, 10);

        juce::String label = "Out " + juce::String(i);
        if (i >= numOuts + audioOutStartIndex && hostedOutputs_ != nullptr)
            label = hostedOutputs_->ghostLabel(i);
        else if (auto* mb = dynamic_cast<ModuleBase*>(module))
            label = mb->getOutputPortLabel(i);
        else if (dynamic_cast<juce::AudioProcessorGraph::AudioGraphIOProcessor*>(module))
            label = (i == 0) ? "Left" : (i == 1) ? "Right" : "Out " + juce::String(i);
        jackAlpha *= dg != nullptr ? dg->labelAlpha(i, false) : 1.0f;
        synth::ui::paintOutputJackLabel(g, synth::theme::themeOf(*this), label, p, labelColour, jackAlpha,
                                        polarityMarkOf(cardBody_.get(), i));
        drawnJacks.push_back({i, p.toFloat(), label});
    }
    if (dg != nullptr)
        dg->finishPaint(g, std::move(drawnJacks), jackAccentColour, labelColour);
    if (hostedOutputs_ != nullptr)
        hostedOutputs_->paintFoldDot(g, jackAccentColour);

    // The card's picture leaves the rings out (its cache draws them over it); a snapshot skips the cache: drawn here.
    if (rasterCache == nullptr || !rasterCache->isRenderingPicture())
        paintModulationRings(g, mod, jackAccentColour);

    // MIDI-mapped badges + the armed-control breathing outline, drawn last so they sit on
    // top of every knob/toggle/combo/header button (ModuleComponentMidiLearn.cpp).
    paintMidiLearnOverlays(g);
    paintAutomatedMarkers(g);
}

// Compact docked port widget (docs/macros/ports.md#how-a-port-is-drawn): a small
// row tinted with the owning macro's colour, showing the port's own NAME (resolved live through
// GraphEditor — the name lives on synth::MacroPort, not this node, so a rename in the Configure
// I/O dialog is reflected the next time this repaints, with nothing to cache or invalidate) and
// its jack(s). Both directions of the pass-through are drawn (the port's own boundary-facing
// side, matching MacroPort::isInput — an external cable's landing point — AND the interior side
// that feeds/is-fed-by a specific member, docs/macros/ports.md#cable-rendering-across-the-boundary's "a manual cable
// drawn after expanding the macro"): getPortForPoint/getPortCenter are otherwise UNCHANGED for these types (just
// compacted, see the getPortCenter branch above), so drag/drop keeps working exactly as it does for every other module.
// Only the interior jack goes unlabelled — the resolved name sits next to the boundary one, mirroring the collapsed
// card's own left/right convention.
//
// The strip behind the widget is painted by the canvas (paintMacroPortStrips), so the widget draws only its jacks and
// its name. The boundary jack (the one on the hull border, where cables from outside land) is a full 10px dot like the
// collapsed card's; the interior jack (on the strip's inner edge, where cables to members start) is a 7px dot. NONE of
// that touches the HIT target: getPortForPoint's `< 10` distance check still grabs a click several px off the smaller
// dot (MacroPortWidgetTests.cpp's `HitTestStaysGenerousAroundTheShrunkJackDot`). The name is painted only at working
// zoom; below it the strip shows dots and the tooltip carries the name.
void ModuleComponent::paintMacroPortWidget(juce::Graphics& g) {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    static const synth::theme::Colors fallbackColors{};
    const auto& themeColors = lf != nullptr ? lf->getTheme().colors : fallbackColors;

    const auto ownership = owner.getMacroController().macroPortOwnerFor(nodeId);
    const juce::String name =
        (ownership.port != nullptr && ownership.port->name.isNotEmpty()) ? ownership.port->name : cardTitle();
    const bool boundaryIsInput = ownership.port != nullptr ? ownership.port->isInput : true;

    // A port with a user colour (MacroPort::colour, set from the Configure I/O modal's swatch)
    // paints its dot in THAT colour; otherwise the kind tint (audioWire for MIDI, accent for
    // AudioCV) — the same fallback the collapsed card's MacroCardComponent uses, so an expanded
    // docked widget and a collapsed card read a port's jack identically.
    // A restore eases the colour (MacroColourGlide.h); an armed live preview never does.
    const auto jackColour = [&](juce::Colour kindTint) {
        const auto resting = effectiveMacroPortJackColour(ownership.port, kindTint);
        if (portColourPreview_.has_value() || ownership.macro == nullptr || ownership.port == nullptr)
            return resting;
        return owner.getMacroController().drawnPortColour(ownership.macro->id, ownership.port->nodeUuid, resting);
    };
    const juce::Colour midiJackColour = jackColour(themeColors.audioWire);
    const juce::Colour cvJackColour = jackColour(themeColors.accent);

    auto dot = [&](int index, bool isInput, juce::Colour colour) {
        const bool isBoundary = isInput == boundaryIsInput;
        const float radius = isBoundary ? 5.0f : 3.5f;
        const auto p = getPortCenter(index, isInput);
        const float alpha = isBoundary ? 1.0f : macroPortNameAlpha(); // the interior dot melts into the boundary one
        if (alpha <= 0.0f)
            return;
        g.setColour(colour.withMultipliedAlpha(alpha));
        g.fillEllipse((float)p.x - radius, (float)p.y - radius, radius * 2.0f, radius * 2.0f);
    };

    if (module->acceptsMidi() || module->producesMidi()) {
        if (module->acceptsMidi())
            dot(0, true, midiJackColour);
        if (module->producesMidi())
            dot(0, false, midiJackColour);
    } else {
        int numIns = 0, numOuts = 0;
        if (auto* mb = dynamic_cast<ModuleBase*>(module)) {
            numIns = mb->getVisibleInputPortCount();
            numOuts = mb->getVisibleOutputPortCount();
        }
        for (int i = 0; i < numIns; ++i)
            dot(i, true, cvJackColour);
        for (int i = 0; i < numOuts; ++i)
            dot(i, false, cvJackColour);
    }

    const float nameAlpha = macroPortNameAlpha();
    if (nameAlpha <= 0.0f)
        return;
    g.setColour(themeColors.textPrimary.withMultipliedAlpha(nameAlpha));
    g.setFont(juce::Font(juce::FontOptions(kMacroPortNameFontSize)));
    // The name starts kMacroPortStripInset from the boundary edge and stops short of the interior
    // jack; a name that does not fit is shortened with an ellipsis, never squeezed. A split stereo port has a
    // second boundary jack on its own row: it carries the same name with " R" so no jack is left unnamed.
    int boundaryJacks = 1;
    if (auto* mb = dynamic_cast<ModuleBase*>(module);
        mb != nullptr && !(module->acceptsMidi() || module->producesMidi()))
        boundaryJacks =
            juce::jmax(1, boundaryIsInput ? mb->getVisibleInputPortCount() : mb->getVisibleOutputPortCount());
    for (int row = 0; row < boundaryJacks; ++row)
        g.drawFittedText(row == 0 ? name : name + " R",
                         macroPortNameArea(boundaryIsInput).translated(0, row * kMacroPortWidgetRowStep),
                         boundaryIsInput ? juce::Justification::centredLeft : juce::Justification::centredRight, 1,
                         1.0f);
}

float ModuleComponent::macroPortNameAlpha() const { return macroPortNameAlphaAtZoom(canvasZoom()); }

// The parent is the canvas content component, whose transform is the zoom (scale + pan).
float ModuleComponent::canvasZoom() const {
    return getParentComponent() != nullptr ? getParentComponent()->getTransform().getScaleFactor() : 1.0f;
}

// Hit tolerances are in card-local pixels, so a canvas zoomed out shrinks them on screen. Growing them by 1/zoom
// keeps the on-screen target size of a zoom-1 card, up to double (zoom 0.5 and below) so neighbouring jacks stay
// apart; zooming in never shrinks them below their base size.
float ModuleComponent::hitToleranceScale() const {
    return juce::jlimit(1.0f, 2.0f, 1.0f / juce::jmax(0.01f, canvasZoom()));
}

bool ModuleComponent::macroPortBoundaryIsOutput() const {
    const auto ownership = owner.getMacroController().macroPortOwnerFor(nodeId);
    return ownership.port != nullptr && !ownership.port->isInput;
}

int ModuleComponent::macroPortJackX(bool isInput) const {
    const int x = isInput ? kMacroPortWidgetJackInset : getWidth() - kMacroPortWidgetJackInset;
    const auto ownership = owner.getMacroController().macroPortOwnerFor(nodeId);
    if (ownership.port == nullptr || isInput == ownership.port->isInput)
        return x; // the boundary jack, or a widget with no owning port yet
    const int boundaryX = ownership.port->isInput ? kMacroPortWidgetJackInset : getWidth() - kMacroPortWidgetJackInset;
    return juce::roundToInt(macroPortInteriorJackX((float)boundaryX, (float)x, macroPortNameAlpha()));
}

juce::Rectangle<int> ModuleComponent::macroPortNameArea(bool boundaryIsInput) const {
    constexpr int kInteriorClearance = kMacroPortWidgetJackInset + 8;
    auto textArea = juce::Rectangle<int>(0, 0, getWidth(), kMacroPortWidgetRowStep);
    if (boundaryIsInput)
        return textArea.withTrimmedLeft(kMacroPortStripInset).withTrimmedRight(kInteriorClearance);
    return textArea.withTrimmedLeft(kInteriorClearance).withTrimmedRight(kMacroPortStripInset);
}

bool ModuleComponent::macroPortNameIsTruncated(const juce::String& name, bool boundaryIsInput) const {
    const juce::Font font{juce::FontOptions(kMacroPortNameFontSize)};
    return juce::GlyphArrangement::getStringWidth(font, name) > (float)macroPortNameArea(boundaryIsInput).getWidth();
}

juce::Colour ModuleComponent::effectiveMacroPortJackColour(const synth::MacroPort* port, juce::Colour kindTint) const {
    // The armed preview wins (one picked colour drives both a MIDI and a CV jack); else the stored
    // colour, else the kind tint -- exactly what resolveMacroPortJackColour yields.
    if (portColourPreview_.has_value())
        return *portColourPreview_;
    return resolveMacroPortJackColour(port, kindTint);
}

juce::Colour ModuleComponent::resolveMacroPortJackColour(const synth::MacroPort* port, juce::Colour kindTint) {
    // A port user colour wins when set; unset (the default, and every older save) falls back to
    // the kind tint — a null port (a docked widget whose port entry has drifted away, which by
    // construction shouldn't happen) is exactly the same "unset", i.e. the kind tint too.
    return (port != nullptr) ? port->colour.value_or(kindTint) : kindTint;
}

juce::String ModuleComponent::hostedParamForDropChannel(int channel) const {
    if (channel <= kUnboundPadKnobChannelBase) {
        const auto& entries = midiLearnableRegistry_->entries();
        const auto entry = (size_t)(kUnboundPadKnobChannelBase - channel);
        return entry < entries.size() ? entries[entry].paramId : juce::String();
    }
    const int si = kUnboundHostedKnobChannelBase - channel;
    if (channel > kUnboundHostedKnobChannelBase || si >= sliders.size() || sliders[si] == nullptr)
        return {};
    const auto id = sliders[si]->getComponentID();
    return id.startsWith("hostedKnob:") ? id.fromFirstOccurrenceOf(":", false, false) : juce::String();
}

int ModuleComponent::hostedKnobSliderIndex(const juce::String& paramId) const {
    if (paramId.isEmpty())
        return -1;
    const auto id = "hostedKnob:" + paramId;
    for (int si = 0; si < sliders.size(); ++si)
        if (sliders[si] != nullptr && sliders[si]->getComponentID() == id)
            return si;
    return -1;
}

std::optional<ModuleComponent::Port> ModuleComponent::getModTargetPortForPoint(juce::Point<int> localPoint) const {
    auto* mod = dynamic_cast<ModuleBase*>(module);
    if (mod == nullptr)
        return std::nullopt;

    if (auto padPort = padSlotPortForPoint(localPoint))
        return padPort;
    if (snapshotsCard_ != nullptr) // the ring's knobs stand on the panel beside the card
        if (const int channel = snapshotsCard_->channelForPoint(localPoint); channel >= 0)
            return Port{snapshotsCard_->knobBoundsOnCard(*snapshotsCard_->knobForChannel(channel)), channel, true,
                        false};

    // Every knob on a plugin card takes a cable. One already modulated answers with its slot's channel; one that is
    // not has no channel until the drop claims a slot, so it answers with a stand-in naming the knob
    // (hostedKnobForDropChannel), and nothing is claimed by just hovering.
    if (auto* hosted = dynamic_cast<synth::HostedPluginModule*>(mod)) {
        for (int si = 0; si < sliders.size(); ++si) {
            auto* knob = sliders[si];
            if (knob == nullptr || !knob->isVisible() || !knob->getBounds().contains(localPoint) ||
                !knob->getComponentID().startsWith("hostedKnob:"))
                continue;
            const int channel =
                hosted->modChannelForParam(knob->getComponentID().fromFirstOccurrenceOf(":", false, false));
            return Port{knob->getBounds(), channel >= 0 ? channel : kUnboundHostedKnobChannelBase - si,
                        /*isInput*/ true,
                        /*isMidi*/ false};
        }
        return std::nullopt;
    }

    const auto targets = mod->getModulationTargets();

    // Resolve each target to ITS knob (bound parameter first, jack label as the fallback) rather
    // than scanning knobs for a label match: only the bound lookup finds "Rate" for "Rate".
    // Only knobs and card faders are modulation targets (showsModulation); other sliders are not addressed this way
    // and neither is anything without a matching CV jack. A knob on an unselected tab keeps its
    // last bounds, so a hidden one (sliderIndexForModTarget says -1) must not swallow a drop.
    // A visible knob wins: a swapped-out sibling shares its cell's bounds and may be listed first; it only
    // takes the drop (the BPM / Div swap) when no visible target matches.
    for (const bool wantVisible : {true, false}) {
        for (const auto& t : targets) {
            const int si = sliderIndexForModTarget(t);
            if (si >= 0 && sliders[si]->isVisible() == wantVisible && sliders[si]->getBounds().contains(localPoint))
                return Port{sliders[si]->getBounds(), t.channelIndex, /*isInput*/ true, /*isMidi*/ false};
        }
    }

    if (thresholdControl != nullptr && thresholdControl->getSlider() != nullptr &&
        thresholdControl->getBounds().contains(localPoint)) {
        for (const auto& t : targets) {
            if (knobNameForModTarget(mod, t) == thresholdControl->getParamName())
                return Port{thresholdControl->getBounds(), t.channelIndex, /*isInput*/ true, /*isMidi*/ false};
        }
    }
    return std::nullopt;
}

// The componentID the card gave the knob a target drives: its bound parameter's display name
// (ModuleComponent::createControls sets every slider's componentID to param->getName(100)), or
// the jack label itself when the target binds to no parameter — the pre-paramId behaviour, kept
// so a module that never sets paramId and whose labels ARE its knob names keeps working unchanged.
juce::String ModuleComponent::knobNameForModTarget(const ModuleBase* mod, const ModulationTarget& target) {
    if (mod != nullptr)
        if (const auto* param = mod->parameterForModTarget(target))
            return param->getName(100);
    return target.name;
}

// Resolves the knob by the target's BOUND parameter (ModuleBase::parameterForModTarget) -- the widget
// bound to that paramId, never a display-name match -- so a jack labelled "Rate" finds the "Rate"
// knob. A target with no bound parameter falls back to the knob named like the jack. The visibility rule
// is getModRingSliderIndex's either way.
int ModuleComponent::sliderIndexForModTarget(const ModulationTarget& target) const {
    // A hosted plugin knob is named by the parameter id the slot holds, not by a RangedAudioParameter.
    if (dynamic_cast<const synth::HostedPluginModule*>(module) != nullptr) {
        const int si = hostedKnobSliderIndex(target.paramId);
        return si >= 0 ? shownRingSliderIndex(si) : -1;
    }
    const auto* mb = dynamic_cast<const ModuleBase*>(module);
    if (const auto* param = mb != nullptr ? mb->parameterForModTarget(target) : nullptr) {
        const int si = sliderParams.indexOf(const_cast<juce::RangedAudioParameter*>(param));
        return si >= 0 ? shownRingSliderIndex(si) : -1;
    }
    return getModRingSliderIndex(target.name);
}

// See the doc comment on the declaration (ModuleComponent.h) -- this is the ONE place a
// cable's landing point is computed, shared by GraphEditor's cable re-anchor pass
// (GraphEditorModHover.cpp) so a click near the drawn ring always hits the cable that lands there.
// The anchor sits just OUTSIDE the ring's own arc rather than on it -- at the same
// rotary-start angle (norm 0.0f, lower-left), radius pushed out by half the ring's stroke width
// (clearing the drawn arc itself) + half the landing dot's own diameter (so the dot's edge, not
// its centre, clears the arc) + a 2px gap, so the dot and the arc never visually overlap. Falls
// back to the default theme's metrics when there is no themed LnF (headless tests) -- the same
// guarded-cast pattern paint() uses.
// half the ring's own stroke width (clears the drawn arc itself) + half the landing dot's
// own diameter (so the dot's EDGE, not its centre, clears the arc) + a 2px gap -- the amount the
// landing radius is pushed OUTWARD from the ring's plain radius. A free function of the LnF alone
// (never the knob's bounds), so both a CARD-local caller (getModTargetKnobAnchor) and a
// KNOB-local one (wantsCablePickupGestureFor's hit-test, which compares against a MouseEvent
// delivered to the knob itself, not the card) can add it to whichever radius they already have in
// their own frame, rather than only being expressible in one specific frame.
float detail::knobLandingRadiusOffsetFor(const juce::Component& component) {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&component.getLookAndFeel());
    static const synth::theme::Metrics fallbackMetrics{};
    const float ringStroke = (lf != nullptr) ? lf->getTheme().metrics.knobRingWidth : fallbackMetrics.knobRingWidth;
    constexpr float kLandingGap = 2.0f;
    return ringStroke * 0.5f + ModuleComponent::kKnobLandingDotDiameter * 0.5f + kLandingGap;
}

float ModuleComponent::knobLandingRadiusOffset() const { return detail::knobLandingRadiusOffsetFor(*this); }

std::optional<juce::Point<float>> ModuleComponent::getModTargetKnobAnchor(int destChannel) const {
    if (dynamic_cast<ModuleBase*>(module) == nullptr)
        return std::nullopt;
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (target.channelIndex != destChannel)
            continue;
        const int si = sliderIndexForModTarget(target);
        // An EQ band the card's knobs are not showing now: its cable heads for the band's chip.
        if (si < 0 && eqBand_ != nullptr)
            return eqBand_->anchorFor(destChannel);
        if (const auto pad = si < 0 ? padKnobForTarget(target) : PadKnob{}; pad.slider != nullptr)
            return modRingPointForNorm(modRingCentreFor(*pad.slider, pad.bounds.toFloat()),
                                       modRingRadiusFor(pad.bounds.toFloat()) + knobLandingRadiusOffset(), 0.0f);
        // A knob on a tab lands its cable only while its tab shows (a hidden one answers -1 above); a target with a
        // gutter jack keeps that jack's row all the same (knobAnchorForVisibleInputJack), so a tab click never moves
        // the card's jack column.
        if (si < 0)
            return std::nullopt;
        // A knob-only target in a More row that is fading out already answers for the folded row, so its cable heads
        // for the More button at once (CableEndGlide). A target with a gutter jack keeps its knob until the fade ends,
        // since its jack joins the gutter column only then.
        if (target.knobOnly && cardBody_ != nullptr && cardBody_->isFoldingAway(*sliders[si]))
            return std::nullopt;
        // CARD-local: sliders[si]->getBounds() is relative to this card (its parent), matching
        // this method's own CARD-local contract (see the declaration's comment).
        if (auto* fader = dynamic_cast<synth::ui::CardFader*>(sliders[si]))
            return fader->getPosition().toFloat() + fader->landingPoint(kKnobLandingDotDiameter);
        if (auto* handle = dynamic_cast<synth::ui::SampleRegionHandle*>(sliders[si])) {
            if (!handle->isOnWave())
                return std::nullopt; // parks (ModuleComponentParkedEnd.cpp)
            return handle->getPosition().toFloat() + handle->landingPoint();
        }
        const auto sliderBounds = sliders[si]->getBounds().toFloat();
        const auto centre = modRingCentreFor(*sliders[si], sliderBounds);
        const float landingRadius = modRingRadiusFor(sliderBounds) + knobLandingRadiusOffset();
        return modRingPointForNorm(centre, landingRadius, 0.0f);
    }
    return std::nullopt;
}

bool ModuleComponent::setModDropTargetChannel(int channelIndex) {
    if (modDropTargetChannel == channelIndex)
        return false;
    modDropTargetChannel = channelIndex;
    if (snapshotsCard_ != nullptr)
        snapshotsCard_->setDropChannel(channelIndex);
    repaint();
    return true;
}

int ModuleComponent::getModRingSliderIndex(const juce::String& paramName) const {
    for (int si = 0; si < sliders.size(); ++si)
        if (sliders[si]->getComponentID() == paramName && showsModulation(*sliders[si]))
            return shownRingSliderIndex(si);
    return -1;
}

// A knob hidden on an unselected tab (or in a folded More row) keeps the bounds it had when last
// laid out, so drawing from them paints a ring over empty card -- UNLESS a layout's swap group shows a
// sibling in its cell (CardBody::isSwappedOut, the ADSR's stage time swapped for its tempo division
// included): that keeps the SAME cell a jack still legitimately lands on, so the jack never falls back to
// the gutter and the card never grows on a swap.
int ModuleComponent::shownRingSliderIndex(int si) const {
    if (!showsModulation(*sliders[si]))
        return -1;
    if (sliders[si]->isVisible())
        return si;
    // A handle off the wave (no sample yet, Instrument mode) still answers for its target, as it draws no jack.
    if (dynamic_cast<const synth::ui::SampleRegionHandle*>(sliders[si]) != nullptr)
        return si;
    return cardBody_ != nullptr && cardBody_->isSwappedOut(*sliders[si]) ? si : -1;
}

// The gutter place of input jack `clamped` when the jacks in `drawn` (packed, ascending) are the ones drawn. Shared by
// getPortCenter and foldedJackCentre, so a jack's place after a fold is the one it takes when the fold has ended.
juce::Point<int> ModuleComponent::gutterInputJackCentre(const std::vector<int>& drawn, int clamped) const {
    constexpr int yStep = 20;
    const int headerHeight = kPortGutterHeaderHeight;
    const int portOffset = module->producesMidi() ? 20 : 0; // clears MIDI Out at (getWidth() - 10, 38)
    int packedIndex = 0;
    for (int d : drawn) {
        if (d == clamped)
            break;
        ++packedIndex;
    }
    const int drawnCount = (int)drawn.size();

    // Multi-column gutter: a 16-jack stack in one column costs ~390px of card height before a
    // single control is placed. Both columns stay on the LEFT: inputs-left / outputs-right is
    // the convention that makes signal flow read left to right, and splitting inputs across
    // both edges costs more in comprehension than the height saves. The interior column being
    // partly covered by its own module while you drag a cable at it is solved by dropping
    // straight onto the destination knob instead (see GraphEditor's mod-drop).
    const int columns = getInputPortColumns();
    if (columns > 1 && drawnCount > 0) {
        const int rows = (drawnCount + columns - 1) / columns;
        const int col = packedIndex / rows;
        const int row = packedIndex % rows;
        return {synth::ui::kJackInset + col * kPortColumnStride, headerHeight + portOffset + row * yStep + 20};
    }
    return {synth::ui::kJackInset, headerHeight + portOffset + packedIndex * yStep + 20}; // Left side, apply offset
}

juce::Point<int> ModuleComponent::getPortCenter(int index, bool isInput) {
    if (module == nullptr)
        return {0, 0};

    if (getType(module) == ModuleType::Attenuverter) {
        return {getWidth() / 2, getHeight() / 2};
    }

    // Macro-port widget: same left-input/right-output convention every other card uses, but the jacks
    // sit kMacroPortWidgetJackInset in from the widget's own edge (the boundary jack lands on the
    // hull border) and on 16px rows. A MIDI port's single jack sits fixed at the first row.
    if (isMacroPortType(getType(module))) {
        const int x = macroPortJackX(isInput);
        if (module->acceptsMidi() || module->producesMidi())
            return {x, kMacroPortWidgetHeaderY};
        int visible = 0;
        if (auto* mb = dynamic_cast<ModuleBase*>(module))
            visible = isInput ? mb->getVisibleInputPortCount() : mb->getVisibleOutputPortCount();
        const int clamped = (visible > 0) ? juce::jlimit(0, visible - 1, index) : 0;
        return {x, kMacroPortWidgetHeaderY + clamped * kMacroPortWidgetRowStep};
    }

    // A shown aux output of a multi-output plugin sits where the fold line and its glide put it.
    if (!isInput && hostedOutputs_ != nullptr)
        if (const auto centre = hostedOutputs_->jackCentre(index))
            return *centre;

    int yStep = 20;
    int headerHeight = kPortGutterHeaderHeight;

    int portOffset = 0;
    if (module->producesMidi()) {
        portOffset = 20; // Additional offset for all ports if MIDI out is present, to avoid collision with MIDI Out at
                         // (getWidth() - 10, 38)
    }

    // Clamp index to visible jack range so wires never terminate at a phantom y
    // below the module. In-bounds indices are unchanged (clamped == index).
    int visible = 0;
    if (auto* mb = dynamic_cast<ModuleBase*>(module)) {
        visible = isInput ? mb->getVisibleInputPortCount() : mb->getVisibleOutputPortCount();
    } else {
        visible = isInput ? module->getTotalNumInputChannels() : module->getTotalNumOutputChannels();
    }
    int clamped = (visible > 0) ? juce::jlimit(0, visible - 1, index) : 0;

    if (isInput) {
        // A knob-bound jack (its ModulationTarget resolves to a visible knob on this card)
        // draws no gutter dot at all -- a cable/routing that names it by this same visible index
        // (portPos in GraphEditorCables.cpp calls this exact function) lands on the knob's own
        // ring-landing anchor instead. This is the ONE place that redirect happens, so every
        // caller -- paint(), getPortForPoint(), and every cable kind's endpoint resolution -- gets
        // it for free without knowing knob-hiding exists.
        if (auto anchor = knobAnchorForVisibleInputJack(clamped))
            return anchor->roundToInt();

        // A knob-only target (no jack of its own) whose knob is out of view, e.g. folded into the More row: the cable
        // ends at the left edge of the More button, which is where the knob will appear, rather than at a gutter row
        // that belongs to a real jack.
        if (const auto* hiddenKnob = moreRowButtonForKnobOnlyJack(clamped))
            return {synth::ui::kJackInset, hiddenKnob->getBounds().getCentreY()};

        // A Sampler handle off the wave: the jack it does not draw is where its cable parks.
        if (const auto parked = offWaveHandleJack(clamped))
            return parked->roundToInt();

        // Not knob-bound: its drawn ROW is its rank among the other non-knob-bound jacks, not its
        // raw visible index -- a knob-bound jack ahead of it in the index order takes no row, so
        // the column packs with no gap where that jack would have sat.
        return gutterInputJackCentre(drawnInputJackIndices(), clamped);
    } else {
        // No additional midiOffset for outputs here, as MIDI out is now fixed.
        return {synth::ui::jackCentreX(getWidth(), false),
                headerHeight + portOffset + clamped * yStep + 20}; // Right side, apply offset
    }
}

std::optional<ModuleComponent::Port> ModuleComponent::getPortForPoint(juce::Point<int> localPoint) {
    if (module == nullptr)
        return std::nullopt;

    if (getType(module) == ModuleType::Attenuverter) {
        return std::nullopt; // Users cannot manually drag connections from the smart wire knob
    }

    int numOuts = module->getTotalNumOutputChannels();
    if (auto* mb = dynamic_cast<ModuleBase*>(module)) {
        numOuts = mb->getVisibleOutputPortCount();
    }

    const float radius = 10.0f * hitToleranceScale();
    // The nearest jack within the tolerance wins, so the widened target never reaches a neighbour's jack.
    auto nearest = [&](std::optional<Port>& best, float& bestDistance, juce::Point<int> p, int index, bool isInput,
                       bool isMidi) {
        const float d = localPoint.toFloat().getDistanceFrom(p.toFloat());
        if (d < radius && d < bestDistance) {
            bestDistance = d;
            best = Port{{p.x - 5, p.y - 5, 10, 10}, index, isInput, isMidi};
        }
    };
    auto hitOutputs = [&]() -> std::optional<Port> {
        std::optional<Port> best;
        float bestDistance = std::numeric_limits<float>::max();
        if (module->producesMidi())
            nearest(best, bestDistance, getMidiPortCenter(true), juce::AudioProcessorGraph::midiChannelIndex, false,
                    true); // Matches paint()
        for (int i = 0; i < numOuts; ++i)
            if (hostedOutputs_ == nullptr || hostedOutputs_->jackHittable(i)) // a folded aux jack is not a target
                nearest(best, bestDistance, getPortCenter(i, false), i, false, false);
        return best;
    };
    // Inputs -- a knob-bound jack is never hit-tested here at all (it draws no gutter dot
    // to click); the knob claims that click via CardKnobSlider's own gesture wiring instead
    // (wireCardKnobModAmountGesture / wantsCablePickupGestureFor, ModuleComponent.cpp).
    auto hitInputs = [&]() -> std::optional<Port> {
        std::optional<Port> best;
        float bestDistance = std::numeric_limits<float>::max();
        if (module->acceptsMidi())
            nearest(best, bestDistance, getMidiPortCenter(false), juce::AudioProcessorGraph::midiChannelIndex, true,
                    true); // Top left near header
        for (int i : drawnInputJackIndices())
            nearest(best, bestDistance, getPortCenter(i, true), i, true, false);
        return best;
    };
    // A docked macro-port widget zoomed out draws its two jacks as one dot: the press picks the boundary side.
    const bool outputsFirst = isMacroPortType(getType(module)) && macroPortBoundaryIsOutput();
    if (auto hit = outputsFirst ? hitOutputs() : hitInputs())
        return hit;
    if (auto hit = outputsFirst ? hitInputs() : hitOutputs())
        return hit;

    return std::nullopt;
}

// Audio Output's "L / Mono" jack (and its Right sibling) and the Oscillator's Restart jack are the only jacks
// with a hover explanation today, so this stays a small special case against isAudioOutputIONode and the
// Oscillator rather than a general per-jack tooltip table -- getPortForPoint() already gives the exact same hit-test
// paint()'s jack dots use, so the tooltip always agrees with what is drawn. Empty for every other
// jack/module, so a control's own setTooltip() (juce::SettableTooltipClient) is unaffected;
// juce::TooltipWindow only calls this while the mouse is actually over this component.
juce::String ModuleComponent::getTooltip() {
    for (auto* dot : parkedDotButtons_)
        if (dot->getBounds().contains(synth::ui::pointerIn(*this)))
            return dot->getTooltip();
    if (const auto shaped = shapedTooltipAtPointer(); shaped.isNotEmpty())
        return shaped;
    if (snapshotsCard_ != nullptr && snapshotsCard_->cutsTitleAt(synth::ui::pointerIn(*this)))
        return cardTitle();
    // A docked port widget's name fades in with zoom; while it is faded, or when it is ellipsised, the tooltip
    // carries the full name.
    if (module != nullptr && isMacroPortType(getType(module))) {
        const auto ownership = owner.getMacroController().macroPortOwnerFor(nodeId);
        if (ownership.port == nullptr)
            return {};
        const bool nameShown =
            macroPortNameAlpha() >= 1.0f && !macroPortNameIsTruncated(ownership.port->name, ownership.port->isInput);
        // A stereo port can switch between one stereo jack and two (Left/Right) jacks from its right-click menu.
        const juce::String hint = owner.getMacroController().stereoPortShape(ownership.port->nodeUuid).has_value()
                                      ? juce::String("Right-click to split or join the left/right jacks")
                                      : juce::String();
        if (nameShown)
            return hint;
        return hint.isEmpty() ? ownership.port->name : ownership.port->name + " - " + hint;
    }
    if (module != nullptr && dynamic_cast<OscillatorModule*>(module) != nullptr) {
        const auto port = getPortForPoint(synth::ui::pointerIn(*this));
        if (port.has_value() && port->isInput && !port->isMidi && port->index == OscillatorModule::kJackGate)
            return OscillatorModule::restartJackTooltip();
        return {};
    }
    if (module != nullptr && dynamic_cast<WavetableOscillatorModule*>(module) != nullptr) {
        const auto port = getPortForPoint(synth::ui::pointerIn(*this));
        if (port.has_value() && port->isInput && !port->isMidi && port->index == WavetableOscillatorModule::kJackGate)
            return OscillatorModule::restartJackTooltip();
        return {};
    }
    if (auto* moduleBase = dynamic_cast<ModuleBase*>(module);
        moduleBase != nullptr && moduleBase->hasStereoAudioInputPair() && moduleBase->isDualIO()) {
        const auto port = getPortForPoint(synth::ui::pointerIn(*this));
        if (port.has_value() && port->isInput && !port->isMidi && port->index == 1)
            return synth::ui::rightFollowsLeftTooltip();
        return {};
    }
    if (module == nullptr || !isAudioOutputIONode(module))
        return {};
    const auto port = getPortForPoint(synth::ui::pointerIn(*this));
    if (!port.has_value() || !port->isInput || port->isMidi)
        return {};
    if (port->index == 0)
        return "L / Mono - one cable here plays on both sides: Right follows Left while Right has no cable";
    if (port->index == 1)
        return synth::ui::rightFollowsLeftTooltip();
    return {};
}

// The header's icon chips, packed from the right edge in 24 px slots: delete, bypass, mute (when the module has one),
// Show Scope (when the card has a scope), Dual I/O (when present). A chip the card lacks takes no slot; a hidden Dual
// I/O keeps its slot. Each chip is the same 18 px square centred on the header (CardChipPaint.h); Attenuverter path:
// all are null, nothing to place.
static void packHeaderButtons(int cardWidth, std::initializer_list<juce::Component*> buttons) {
    int slot = 0;
    for (juce::Component* button : buttons) {
        if (button == nullptr)
            continue;
        button->setBounds(synth::ui::cardHeaderChipBounds(cardWidth, slot++));
    }
}

void ModuleComponent::resized() {
    if (module == nullptr)
        return;

    // The compact macro-port widget creates no header buttons and no body controls
    // (see the constructor's isMacroPortType guard and layoutMacroPortWidget) — nothing here needs
    // positioning.
    if (isMacroPortType(getType(module)))
        return;
    syncPortAccessibility();

    packHeaderButtons(getWidth(),
                      {deleteButton.get(), bypassButton.get(), muteButton.get(), scopeToggle.get(), dualIOButton.get(),
                       snapshotsCard_ != nullptr ? &snapshotsCard_->button() : nullptr});

    // Edit Layout is drawing the card at another size on its way to the laid-out one: the body stays where its glide
    // puts it (setLayoutHeld), and the full-width blocks follow the drawn size.
    if (layoutHeld_) {
        layoutHeldBlocks();
        if (cardBody_ != nullptr) // only a width glide moves anything: Edit Layout's held body is the editor's to place
            cardBody_->rideRightEdge(heightGlide_ != nullptr ? heightGlide_->rideOffset() : 0);
        syncModDotButtons();
        return;
    }

    if (getType(module) == ModuleType::ParametricEQ) {
        layoutParametricEQ();
        return;
    }

    // ADSR now falls through to the generic default layout below (see updateLayout()'s
    // comment) — no bespoke apply-pass branch needed here any more.

    // --- MIDI Keyboard Layout ---
    if (getType(module) == ModuleType::MidiKeyboard) {
        layoutMidiKeyboardCard(); // the Octave row and the keys; ModuleComponentMidiKeyboardCard.cpp
        return;
    }

    // --- Default Layout ---
    layoutDefaultContent(/*apply*/ true);
    syncModDotButtons(); // the dots follow their knobs
    syncParkedDotButtons();
}

void ModuleComponent::refreshPortLayout() {
    if (module == nullptr)
        return;

    updateLayout();
    owner.handleModuleResized(this);
    repaint();
}

void ModuleComponent::setOutputDeviceInfoText(const juce::String& text) {
    // A no-op on every module except Audio Output: the card layout never changes (this only
    // affects a paint-time text draw), so unlike refreshPortLayout above there is nothing to
    // re-measure — just invalidate the cached image if the text actually changed.
    if (module == nullptr || !isAudioOutputIONode(module) || outputDeviceInfoText == text)
        return;

    outputDeviceInfoText = text;
    repaint();
}

juce::Rectangle<float> ModuleComponent::outputCardIconBoundsForTest(const synth::theme::AppLookAndFeel& lf) {
    // Mirrors the title's own font — theme.type.h2, bold — set in AppLookAndFeel::drawModulePanel.
    const juce::Font titleFont(juce::FontOptions(lf.getTheme().type.h2, juce::Font::bold));

    // JUCE exposes no direct cap-height accessor. 0.72x ascent is the standard sans-serif
    // approximation (Inter — embedded for every UI face here, see docs/layout/theming.md — sits close
    // this) and tracks the visible capital/x-height glyph ink far more closely than the full
    // ascent+descent box drawText centres text within: most of a title sits above the descender
    // clearance that box reserves, so centring on THAT box reads slightly low against the glyphs
    // actually on screen.
    const float capHeight = titleFont.getAscent() * 0.72f;

    // Header band geometry, copied from AppLookAndFeel::drawModulePanel (body = bounds.reduced(2);
    // header = body.withHeight(24), passed down from paint() below as literal 24): the same
    // vertically-centred text-box math drawText itself uses, so this converges on the same
    // baseline drawText would place the title on.
    constexpr float kHeaderTop = 2.0f;
    constexpr float kHeaderHeight = 24.0f;
    const float textBoxTop = kHeaderTop + (kHeaderHeight - titleFont.getHeight()) * 0.5f;
    const float baseline = textBoxTop + titleFont.getAscent();
    const float capCentreY = baseline - capHeight * 0.5f;

    // Sized to the title's cap-height (not the full header band) and right-aligned to the activity
    // LED's own right edge — fillEllipse(6, 8, 8, 8) a few lines below, right edge at x=14 — so the
    // gap to the title's left inset (22, see drawModulePanel) stays the same 8px the LED's absence
    // already reserves, whatever the icon's resulting width turns out to be.
    constexpr float kIconRightEdge = 14.0f;
    return juce::Rectangle<float>(kIconRightEdge - capHeight, capCentreY - capHeight * 0.5f, capHeight, capHeight);
}
