// CardBody.cpp -- building a card body's widgets and keeping their bindings: one widget per plan item,
// created exactly as the generic card always created it (same widget class, componentID, style,
// attachment, MIDI Learn registration and modulation-amount gesture), the faders, segmented switches
// and steppers a layout may ask for, plus the views and teardown.
// Layout is CardBodyLayout.cpp; the More row is CardBodyMoreRow.cpp; tab strips are CardBodyTabs.cpp.
#include "CardBody.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardBodyLanes.h"
#include "CardBodyMoreButton.h"
#include "CardBodyQueries.h"
#include "CardBodySwapMotion.h"
#include "CardBodyViews.h"
#include "CardLayoutOverride.h"
#include "LaneHairline.h"
#include "ModuleCardBodyHost.h"
#include "ModuleCardLayoutResolver.h"
#include "Modules/MacroControlModule.h"
#include "Modules/MasterModule.h"
#include "Modules/ModuleBase.h"
#include "PolarityMarks.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/CardWidgets/CardButton.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Graph/CardWidgets/CardStepperBinding.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/CardWidgets/NoteLengthFader.h"
#include "UI/Graph/CardWidgets/NoteLengthKnob.h"
#include "UI/Graph/CardWidgets/PitchKeyPill.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/CardKnobSlider.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/ParkedDotMetrics.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/ModuleViews/HardwarePort/HardwarePortView.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include "UI/ModuleViews/SequencerKey/SequencerKeyField.h"
#include "UI/ModuleViews/ThresholdControlComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth {

namespace {

// A choice whose two or three values need a sentence of explanation carries it as its tooltip; every other choice
// is named by the accessibility pass (the parameter's name) once the card has built.
juce::String explainedChoiceTooltip(const juce::String& paramId) {
    if (paramId == "rateMode")
        return "Rate. Follow notes: the note's pitch. Fixed: the Fixed rate in Hz, whatever note plays.";
    if (paramId == "resonanceMode")
        return "Resonance Mode. Peak: a peak at the cutoff. Whole Shape: sharpens the drawn shape.";
    if (paramId == "grainShape")
        return "Grain Shape. Hann round, Smooth soft, Sharp rhythmic";
    return {};
}

// Phase and Rand on the two oscillators only act when a note starts, so their tooltip says so: moving them on a
// sounding note changes nothing, and a knob that seems dead looks broken.
juce::String explainedKnobTooltip(juce::AudioProcessor& module, const juce::RangedAudioParameter& param) {
    auto* mb = dynamic_cast<ModuleBase*>(&module);
    if (mb == nullptr)
        return {};
    const auto& paramId = param.paramID;
    // Pluck's Body and Mallet's Resonator are the same idea on two instruments, so they share their words; Tremolo
    // sits beside Resonator on the Mallet card and says plainly that it is something else.
    if (mb->getModuleType() == ModuleType::Pluck && paramId == "body")
        return param.getName(100) + ". How much the instrument's body resonance rings under the note";
    if (mb->getModuleType() == ModuleType::Mallet && paramId == "resonator")
        return param.getName(100) + ". How much the instrument's body resonance rings under the note";
    if (mb->getModuleType() == ModuleType::Mallet && paramId == "tremolo")
        return param.getName(100) + ". How deep the volume wobbles, about 5 times a second, like a vibraphone's motor.";
    if (mb->getModuleType() == ModuleType::Sampler && paramId == "pitchSpread")
        return param.getName(100) + ". Random pitch for each new grain";
    if (mb->getModuleType() == ModuleType::Sampler && paramId == "stereoSpread")
        return param.getName(100) + ". Random pan for each new grain";
    if (mb->getModuleType() == ModuleType::Sampler && paramId == "scan")
        return param.getName(100) + ". Read speed through the sample; 0 freezes";
    if (mb->getModuleType() != ModuleType::Oscillator && mb->getModuleType() != ModuleType::Wavetable)
        return {};
    if (paramId == "phase")
        return param.getName(100) + ". Where each new note starts the wave, in degrees; a sounding note is unchanged";
    if (paramId == "randomPhase")
        return param.getName(100) + ". How far each unison voice's start is randomised on every new note";
    return {};
}

bool isAdsrCard(juce::AudioProcessor& module) {
    auto* mb = dynamic_cast<ModuleBase*>(&module);
    return mb != nullptr && mb->getModuleType() == ModuleType::ADSR;
}

// Every float knob is a rotary. The ADSR's put their text box ABOVE the dial so the readout sits over
// its knob rather than under it as a caption; every other module keeps it below.
void setFloatKnobStyle(juce::Slider& slider, bool adsr) {
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(adsr ? juce::Slider::TextBoxAbove : juce::Slider::TextBoxBelow, false, 50, 20);
}

// The four ADSR time parameters keep a linear parameter range (a skewed one would worsen the untrusted
// in-[0,1] rescale heuristic for model-authored patches, docs/modules/modules.md#adsr-envelope-module),
// so the knob gets the 0.3 skew instead. It MUST run after the SliderParameterAttachment is built: the
// attachment installs a range driven by conversion lambdas, which ignore any skew set on it, so the
// range is replaced by a plain already-skewed one. getValue()/setValue() still exchange real units.
void applyAdsrTimeSkew(juce::Slider& slider, const juce::RangedAudioParameter& param) {
    const auto& id = param.paramID;
    if (id != "attack" && id != "hold" && id != "decay" && id != "release")
        return;
    const auto& r = param.getNormalisableRange();
    slider.setNormalisableRange(
        juce::NormalisableRange<double>((double)r.start, (double)r.end, (double)r.interval, 0.3));
}

// Narrows a slider to the layout's range within the parameter's own. Like applyAdsrTimeSkew it MUST run
// after the SliderParameterAttachment (and after that skew), which would otherwise replace the range; it
// keeps the slider's current skew so the ADSR times stay skewed, and otherwise the parameter's own curve
// across the narrowed part of its travel. A range that misses the parameter's leaves the full one. The
// slider only clamps its display: the parameter keeps any value it is given.
void applyLayoutRange(juce::Slider& slider, const juce::RangedAudioParameter& param,
                      const std::optional<juce::Range<double>>& range) {
    if (!range.has_value() || dynamic_cast<const juce::AudioParameterFloat*>(&param) == nullptr)
        return;
    const auto& full = param.getNormalisableRange();
    const auto narrowed = range->getIntersectionWith(juce::Range<double>((double)full.start, (double)full.end));
    if (narrowed.isEmpty())
        return;
    const double sliderSkew = slider.getNormalisableRange().skew;
    if (sliderSkew != 1.0) {
        slider.setNormalisableRange(
            juce::NormalisableRange<double>(narrowed.getStart(), narrowed.getEnd(), (double)full.interval, sliderSkew));
        return;
    }
    const double startPos = full.convertTo0to1((float)narrowed.getStart());
    const double endPos = full.convertTo0to1((float)narrowed.getEnd());
    juce::NormalisableRange<double> curved(
        narrowed.getStart(), narrowed.getEnd(),
        [full, startPos, endPos](double, double, double position) {
            return (double)full.convertFrom0to1((float)(startPos + position * (endPos - startPos)));
        },
        [full, startPos, endPos](double, double, double value) {
            return ((double)full.convertTo0to1((float)value) - startPos) / (endPos - startPos);
        },
        [full](double start, double end, double value) {
            return juce::jlimit(start, end, (double)full.snapToLegalValue((float)value));
        });
    curved.interval = (double)full.interval;
    slider.setNormalisableRange(curved);
}

// The Oscillator waveform choice {"Sine", "Square", "Saw", "Triangle"} (in that order) gets a glyph per
// item; CardBody::retintWaveformItems draws them again on a theme switch, finding the combo by this same item set.
bool isWaveformChoice(const juce::StringArray& choices) {
    return choices.size() == 4 && choices[0] == "Sine" && choices[1] == "Square" && choices[2] == "Saw" &&
           choices[3] == "Triangle";
}

// The parameters whose choices are note lengths ("1/8", "1/8T", "1/8D"): the ADSR stage divisions, the Delay's time
// division, the LFO's sync rate and the sequencers' step rate.
bool isNoteLengthParameter(const juce::String& paramId) {
    return paramId == "attackDiv" || paramId == "holdDiv" || paramId == "decayDiv" || paramId == "releaseDiv" ||
           paramId == "timeDiv" || paramId == "rateSync" || paramId == "rate";
}

void fillWaveformItems(juce::ComboBox& combo, const juce::StringArray& choices, juce::LookAndFeel& lnf) {
    using synth::theme::Icon;
    const Icon icons[4] = {Icon::WaveformSine, Icon::WaveformSquare, Icon::WaveformSaw, Icon::WaveformTriangle};
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&lnf);
    for (int i = 0; i < 4; ++i) {
        std::unique_ptr<juce::Drawable> icon;
        if (lf != nullptr)
            icon = lf->getIcon(icons[i]); // may be null headless
        combo.getRootMenu()->addItem(i + 1, choices[i], true, false, std::move(icon));
    }
}

} // namespace

void CardBody::retintWaveformItems(juce::ComboBox& combo, juce::LookAndFeel& lnf) {
    if (dynamic_cast<synth::theme::AppLookAndFeel*>(&lnf) == nullptr) // headless: no glyphs to draw
        return;
    juce::StringArray choices;
    for (int i = 0; i < combo.getNumItems(); ++i)
        choices.add(combo.getItemText(i));
    if (!isWaveformChoice(choices))
        return;
    const int selected = combo.getSelectedId();
    combo.clear(juce::dontSendNotification);
    fillWaveformItems(combo, choices, lnf);
    combo.setSelectedId(selected, juce::dontSendNotification); // no notification: the parameter does not move
}

CardBody::CardBody(ModuleComponent& card, juce::AudioProcessor& module, const std::optional<CardLayout>& layout,
                   const std::vector<CardDimRule>& dimRules)
    : CardBody(std::make_unique<ModuleCardBodyHost>(card), module, layout, dimRules) {}

CardBody::CardBody(std::unique_ptr<CardBodyHost> host, juce::AudioProcessor& module,
                   const std::optional<CardLayout>& layout, const std::vector<CardDimRule>& dimRules)
    : host_(std::move(host))
    , module_(&module)
    , plan_(CardBodyPlan::forModule(module, layout, dimRules))
    , layout_(layout) {}

CardBody::CardBody(std::unique_ptr<CardBodyHost> host, const CardLayout& face, const FaceParamResolver& resolve,
                   int bandKnobs)
    : host_(std::move(host))
    , plan_(CardBodyPlan::forFace(face, resolve, bandKnobs))
    , layout_(face) {}

// An item's own node, or the host's when the item is the body's own module's.
juce::AudioProcessorGraph::NodeID CardBody::nodeOf(const CardBodyItem& item) const {
    return item.node.uid != 0 ? item.node : host_->ownNode();
}

// The layout chain (docs/layout/module-card-layout.md#where-a-layout-comes-from): the node's own
// override, then the type's stored default in `store` (the app binds one per GraphEditor,
// ModuleCardLayoutBinding), then the code default, then automatic. A card built on a processor that
// is not a graph node (tests) has no override. The override and the store's revision are recorded so
// isStaleFor can tell, without reading the store, that the card must be rebuilt.
std::unique_ptr<CardBody> CardBody::createFor(ModuleComponent& card, juce::AudioProcessor& module,
                                              const juce::AudioProcessorGraph& graph,
                                              juce::AudioProcessorGraph::NodeID nodeId, ModuleCardLayoutStore* store) {
    if (!cardBodyBuildsWidgetsFor(module))
        return nullptr;
    juce::StringArray paramIds;
    for (auto* param : module.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
            paramIds.add(ranged->paramID);
    const auto type = AIStateMapper::getFactoryTypeName(&module);
    const auto stored = getCardLayoutOverride(graph, nodeId);
    const auto resolved = resolveModuleCardLayout(type, stored, store, DefaultCardLayouts::builtIn(), &paramIds);
    auto body = std::make_unique<CardBody>(card, module, resolved.layout, resolved.dimRules);
    body->builtFromOverride_ = stored.isVoid() ? juce::String() : juce::JSON::toString(stored, true);
    body->store_ = store;
    body->builtFromRevision_ = store != nullptr ? store->getRevision(type) : 0;
    return body;
}

bool CardBody::isStaleFor(const juce::AudioProcessorGraph::Node& node) const {
    const auto& stored = node.properties[kCardLayoutNodeProperty];
    const juce::String current = stored.isObject() ? juce::JSON::toString(stored, true) : juce::String();
    if (current != builtFromOverride_)
        return true;
    const auto* store = store_.get();
    return store != nullptr && module_ != nullptr &&
           store->getRevision(AIStateMapper::getFactoryTypeName(module_)) != builtFromRevision_;
}

void CardBody::createViews() {
    viewFades_.resize(plan_.items.size());
    for (int i = 0; i < (int)plan_.items.size(); ++i) {
        auto& item = plan_.items[(size_t)i];
        if (item.kind != CardBodyItem::Kind::View)
            continue;
        if (const auto* factory = findCardViewFactory(item.view)) {
            if (auto view = module_ != nullptr ? factory->create(*module_) : nullptr) {
                host_->hostComponent().addAndMakeVisible(view.get());
                view->setVisible(item.open);
                item.widget = views_.add(view.release());
                attachViewFade(i);
            }
        }
    }
}

// Declaration order, each widget followed by its caption: the child order (and therefore Tab and
// accessibility order) the generic card has always had, whatever order the layout places them in.
void CardBody::createParameterWidgets() {
    for (auto& item : plan_.items) {
        if (item.consumed)
            continue; // stands in an XY pad
        if (item.kind == CardBodyItem::Kind::XYPad)
            createXYPad(item, *item.param, *item.partner);
        else if (item.kind == CardBodyItem::Kind::Button)
            createButton(item, *item.param);
        else if (item.kind == CardBodyItem::Kind::Choice)
            createChoice(item, *static_cast<juce::AudioParameterChoice*>(item.param));
        else if (item.kind == CardBodyItem::Kind::Knob || item.kind == CardBodyItem::Kind::KnobLarge)
            createKnob(item, *item.param);
        else if (item.kind == CardBodyItem::Kind::Toggle)
            createToggle(item, *static_cast<juce::AudioParameterBool*>(item.param));
        else if (CardBodyItem::isVerticalFader(item.kind) || item.kind == CardBodyItem::Kind::FaderH)
            createFader(item, *item.param);
        else if (item.kind == CardBodyItem::Kind::Segmented)
            createSegmented(item, *item.param);
        else if (item.kind == CardBodyItem::Kind::Stepper)
            createStepper(item, *static_cast<juce::AudioParameterInt*>(item.param));
    }
    markPitchKnob();
    startPolarityMarks();
    refreshPolarityChips(); // a face has no marks to say which way its chips are set
    styleFooterItems();
    createSectionHeaders();
    createTabStrips();
    if (hasMoreRow())
        createMoreButton();
    attachMoreAndSectionFades();
    applyVisibility();
    startWatchingConditions();
}

// Once every widget exists: the Song key switch shows its state round the knob it belongs to.
void CardBody::markPitchKnob() {
    for (auto& item : plan_.items)
        if (auto* pill = dynamic_cast<synth::ui::PitchKeyPill*>(item.widget)) {
            pill->setAnchor(plan_.sections.empty() || item.section < 0 ||
                                    plan_.sections[(size_t)item.section].titlePitchKey < 0
                                ? 0.0f
                                : 1.0f);
            const auto& pitchKey = *dynamic_cast<ModuleBase&>(*item.module).getPitchKey();
            if (auto* knob = dynamic_cast<juce::Slider*>(findWidget(pitchKey.pitchParamId()));
                knob != nullptr && knob->isRotary()) // a layout may show it as a fader, which has no ring to mark
                pill->markLandingsOn(*knob);
        }
}

// A footer or row toggle is the small pill, and so is a lane's or the mode row's; a footer caption sits inline, in the
// pill's text size, and so does a mode row's choice at the right end (every control of it but the first).
void CardBody::styleFooterItems() {
    for (int index = 0; index < (int)plan_.items.size(); ++index) {
        auto& item = plan_.items[(size_t)index];
        const auto* section = item.section >= 0 ? &plan_.sections[(size_t)item.section] : nullptr;
        const bool modeSelector = plan_.isModeSelector(index);
        const bool inlineRow =
            section != nullptr && (section->footer || section->row || (section->mode && !modeSelector));
        if (!inlineRow) {
            if (auto* label = dynamic_cast<juce::Label*>(item.label))
                label->setBorderSize(
                    juce::BorderSize<int>(1, cardbody::kCaptionSideInset, 1, cardbody::kCaptionSideInset));
            if (auto* toggle = dynamic_cast<juce::ToggleButton*>(item.widget);
                toggle != nullptr && item.pill && section != nullptr && section->lane)
                synth::ui::setTogglePillStyle(*toggle, true);
            continue;
        }
        if (auto* toggle = dynamic_cast<juce::ToggleButton*>(item.widget); toggle != nullptr && item.pill)
            synth::ui::setTogglePillStyle(*toggle, true);
        if (auto* label = dynamic_cast<juce::Label*>(item.label)) {
            label->setFont(synth::theme::AppLookAndFeel::uiFont(synth::theme::AppLookAndFeel::kTogglePillFontHeight));
            // Among a flowed section's cells a knob's caption stands over its dial, as in a lane; a box's leads it.
            const bool overDial =
                section->flows() && (item.kind == CardBodyItem::Kind::Knob ||
                                     item.kind == CardBodyItem::Kind::KnobLarge || item.isVerticalFader(item.kind));
            label->setJustificationType(overDial ? juce::Justification::centred : juce::Justification::centredLeft);
            const int right = overDial ? cardbody::kCaptionSideInset : 5;
            label->setBorderSize(juce::BorderSize<int>(1, cardbody::kCaptionSideInset, 1, right));
        }
    }
}

// A group whose one control is captioned with the group's own title says the word once: the caption is emptied and
// takes no slot (CardBodyGeometry's kCaptionMergedProperty), the title stays. A group with more controls keeps every
// caption.
void CardBody::mergeRepeatedCaption(const CardBodyPlan::Section& section) {
    if (section.lane || section.items.size() != 1 || !section.title.has_value())
        return;
    const auto& item = plan_.items[(size_t)section.items.front()];
    auto* label = dynamic_cast<juce::Label*>(item.label);
    if (label == nullptr || item.swapGroup >= 0 || !label->getText().trim().equalsIgnoreCase(section.title->trim()))
        return;
    label->getProperties().set(cardbody::kCaptionMergedProperty, true);
    label->setText({}, juce::dontSendNotification);
    label->setBounds(label->getBounds().withHeight(0));
}

// A titled section's header row: a small caption-style label, in the title's own case (UI text is
// never all caps). Created after every parameter widget so child, Tab and screen-reader order stay
// the declaration order; a header takes no focus.
void CardBody::createSectionHeaders() {
    for (auto& section : plan_.sections) {
        if ((section.row || section.lane) && !section.footer) {
            auto* rule = new cardbody::LaneHairline();
            widgets_.add(rule);
            host_->hostComponent().addAndMakeVisible(rule);
            section.divider = rule;
        }
        if (!section.hasHeader())
            continue;
        // A lane's title is a header in its own case (never all caps:
        // docs/development/accessibility.md#no-all-caps-ui-text), bold with a little letter spacing, centred over the
        // lane, with a hairline under it.
        const bool lane = section.lane;
        auto* header = new juce::Label("sectionHeader", section.title->trim());
        widgets_.add(header);
        if (lane) {
            cardbody::styleLaneTitle(*header);
            if (section.titlePitchKey >= 0)
                header->setJustificationType(juce::Justification::centredLeft);
            auto* titleRule = new cardbody::LaneHairline();
            widgets_.add(titleRule);
            host_->hostComponent().addAndMakeVisible(titleRule);
            section.titleRule = titleRule;
        }
        if (!lane) {
            header->setComponentID("cardSectionHeader");
            // Top-aligned: the group's outlines in Edit Layout reach up into the header row, and a centred title
            // would sit against the first outline's border.
            header->setJustificationType(juce::Justification::topLeft);
            header->setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
            header->setInterceptsMouseClicks(false, false);
            header->setWantsKeyboardFocus(false);
        }
        host_->hostComponent().addAndMakeVisible(header);
        section.header = header;
        mergeRepeatedCaption(section);
    }
}

// A renamed control keeps its full parameter name in the caption's tooltip, so the rename never hides
// what the control is.
static void nameRenamedCaption(juce::Label& label, const CardBodyItem& item, juce::RangedAudioParameter& param) {
    if (item.caption.has_value())
        label.setTooltip(param.getName(100));
}

// juce::ComboBox::mouseDown already refuses to open its popup on a right click, so a plain combo takes
// the card as a mouse listener for right-click MIDI Learn without a right-click-safe subclass.
//
// A note-length choice (a stage's division, the Delay time, the LFO sync rate) is a NoteLengthBox: it is a ComboBox, so
// the attachment, MIDI Learn and the card's bookkeeping below treat it as one, but it opens the S/T/D chip popup.
void CardBody::createChoice(CardBodyItem& item, juce::AudioParameterChoice& param) {
    if (item.keyField) {
        createKeyField(item, param);
        return;
    }
    juce::ComboBox* combo = nullptr;
    if (isNoteLengthParameter(param.paramID))
        combo = new synth::ui::NoteLengthBox();
    else
        combo = new juce::ComboBox();
    widgets_.add(combo);
    combo->setComponentID(param.getName(100)); // test mode finds a choice by its name, like a knob
    if (auto* noteLength = dynamic_cast<synth::ui::NoteLengthBox*>(combo)) {
        noteLength->setChoices(param.choices);
        noteLength->setCompact(item.swapGroup >= 0 &&
                               CardBodyItem::isVerticalFader(plan_.swapGroups[(size_t)item.swapGroup].cellKind));
    } else if (isWaveformChoice(param.choices))
        fillWaveformItems(*combo, param.choices, host_->hostComponent().getLookAndFeel());
    else
        combo->addItemList(param.choices, 1);
    host_->hostComponent().addAndMakeVisible(combo);
    combo->setTooltip(explainedChoiceTooltip(param.paramID));
    host_->bindLearnableControl(
        *combo, &param, item.node,
        true); // its text is a child label that takes the press // its text is a child label that takes the press
    comboAttachments_.add(new juce::ComboBoxParameterAttachment(param, *combo));

    auto* label = new juce::Label(param.getName(100), item.captionText());
    nameRenamedCaption(*label, item, param);
    widgets_.add(label);
    host_->addCombo(*combo, param, *label, item.node);
    host_->hostComponent().addAndMakeVisible(label);
    item.widget = combo;
    item.label = label;
}

// The sequencers' Key cell holds the follow-or-own key field instead of the Key combo. It is bound to no single
// parameter (a pick writes Key, Scale and Follow Song Key together), so it gets no attachment and no MIDI Learn; the
// card wires its transport and undo record on its 15 Hz tick (ModuleComponentSequencerCard.cpp).
void CardBody::createKeyField(CardBodyItem& item, juce::AudioParameterChoice& param) {
    auto* sequencer = dynamic_cast<SequencerModuleBase*>(item.module);
    jassert(sequencer != nullptr);
    auto* field = new synth::ui::SequencerKeyField(*sequencer);
    widgets_.add(field);
    host_->hostComponent().addAndMakeVisible(field);

    auto* label = new juce::Label(param.getName(100), item.captionText());
    nameRenamedCaption(*label, item, param);
    widgets_.add(label);
    host_->addComboCaption(*label, item.node);
    host_->hostComponent().addAndMakeVisible(label);
    item.widget = field;
    item.label = label;
}

// The componentID stays the parameter's display name: the bespoke cards (Sequencer, Macros, EQ,
// envelope) and the tests find knobs by it. The card is the knob's mouse listener for right-click
// MIDI Learn; it owns this body, so it outlives every widget here.
void CardBody::createKnob(CardBodyItem& item, juce::RangedAudioParameter& param) {
    const bool isFloat = dynamic_cast<juce::AudioParameterFloat*>(&param) != nullptr;
    // A knob on a note-division choice is the length knob with the S | T | D picker under it.
    auto* divisions = dynamic_cast<juce::AudioParameterChoice*>(&param);
    if (divisions != nullptr && !synth::ui::NoteLengthSteps::of(divisions->choices).has_value())
        divisions = nullptr;
    auto* lengths = divisions != nullptr ? new synth::ui::NoteLengthKnob() : nullptr;
    auto* knob = lengths != nullptr ? lengths : new synth::ui::CardKnobSlider();
    widgets_.add(knob);
    knob->setComponentID(param.getName(100));
    if (isFloat) {
        setFloatKnobStyle(*knob, isAdsrCard(*item.module));
    } else {
        knob->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 50, 20);
    }
    if (item.small) // the lane grid's Out lane: a smaller dial with a shorter value box
        knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, cardbody::kSmallKnobTextBoxWidth,
                              cardbody::kSmallKnobTextBoxHeight);
    host_->hostComponent().addAndMakeVisible(knob);
    knob->setTooltip(item.small && cardbody::isOutputControlId(param.paramID)
                         ? item.captionText() + ". " + cardbody::kOutputControlTip // an Out lane's output control
                         : explainedKnobTooltip(*item.module, param));
    host_->bindLearnableControl(*knob, &param, item.node);
    host_->wireKnobGestures(*knob, *knob, &param, item.node);
    sliderAttachments_.add(new juce::SliderParameterAttachment(param, *knob));
    knob->glideOnRestore(synth::ui::restoreGlideKey(*item.module, param));
    if (isFloat)
        applyAdsrTimeSkew(*knob, param);
    applyLayoutRange(*knob, param, item.range);
    if (lengths != nullptr) {
        paramAttachments_.add(lengths->bindTo(*divisions, item.captionText(), widgetsAlive_).release());
        host_->registerLearnable(lengths->getPicker(), &param, item.node);
        host_->listenToMouse(lengths->getPicker(), item.node, false); // right click: the control menu
    }

    auto* label = new juce::Label(param.getName(100), item.captionText());
    nameRenamedCaption(*label, item, param);
    widgets_.add(label);
    host_->addSlider(*knob, param, *label, item.node);
    label->setJustificationType(juce::Justification::centred);
    host_->hostComponent().addAndMakeVisible(label);
    item.widget = knob;
    item.label = label;
    // A Macros knob's own response curve shows as the ring round its output jack, not on the knob.
    if (const auto* macros = dynamic_cast<const MacroControlModule*>(item.module); macros != nullptr) {
        if (const int index = macroIndexOf(param.paramID); index >= 0) {
            showBipolarValues(*knob, item, index);
            addPolarityChip(*knob, index, item.node);
        }
    }
}

void CardBody::createToggle(CardBodyItem& item, juce::AudioParameterBool& param) {
    if (item.pitchKey) {
        createPitchKeyPill(item, param);
        return;
    }
    auto* toggle = new juce::ToggleButton(item.captionText());
    widgets_.add(toggle);
    host_->addToggle(*toggle, item.node);
    toggle->setComponentID(param.getName(100));
    if (item.caption.has_value()) // the caption's own spelling when it only differs from the name in case
        toggle->setTooltip(item.captionText().equalsIgnoreCase(param.getName(100)) ? item.captionText()
                                                                                   : param.getName(100));
    if (item.sync) { // the word is not drawn (the glyph is), but it still sizes the pill and names it
        toggle->setButtonText(synth::ui::actiontext::kSync);
        toggle->setTitle(synth::ui::actiontext::kSync);
        toggle->setTooltip(synth::ui::actiontext::kSyncTip);
        synth::ui::setTogglePillGlyph(*toggle, synth::theme::kSyncGlyph);
    }
    // Master's Safety limiter says what it does, not just its name.
    if (param.paramID == MasterModule::kSafetyLimiterId && dynamic_cast<MasterModule*>(item.module) != nullptr)
        toggle->setTooltip(MasterModule::kSafetyLimiterTooltip);
    // The Sampler's Chords says what it changes: one cloud per held note instead of one for the last note.
    if (auto* mb = dynamic_cast<ModuleBase*>(item.module);
        param.paramID == "chords" && mb != nullptr && mb->getModuleType() == ModuleType::Sampler)
        toggle->setTooltip("Chords. A grain cloud per held note; off follows the last note");
    // The label says what the switch does; only the tooltip can say when to leave it off.
    if (param.paramID == "sendOwnKeys")
        toggle->setTooltip("Send the keys played on the synth back to it. Leave off unless its Local Control is off.");
    host_->hostComponent().addAndMakeVisible(toggle);
    host_->bindLearnableControl(*toggle, &param, item.node);
    if (param.paramID == "poly")
        installPolyPill(*toggle, param, item.node);
    else
        buttonAttachments_.add(new juce::ButtonParameterAttachment(param, *toggle));
    item.widget = toggle;
}

// The Song key switch: the pill's switch half is the parameter's toggle; the card wires its undo record and the song
// key on its 15 Hz tick (CardKeyPickers.cpp).
void CardBody::createPitchKeyPill(CardBodyItem& item, juce::AudioParameterBool& param) {
    auto* pill = new synth::ui::PitchKeyPill(*dynamic_cast<ModuleBase&>(*item.module).getPitchKey());
    widgets_.add(pill);
    auto& toggle = pill->getSwitch();
    host_->addToggle(toggle, item.node);
    toggle.setComponentID(param.getName(100));
    host_->hostComponent().addAndMakeVisible(pill);
    host_->bindLearnableControl(toggle, &param, item.node);
    buttonAttachments_.add(new juce::ButtonParameterAttachment(param, toggle));
    item.widget = pill;
}

// The Poly pill is not a plain toggle: a click asks PolyChainController to switch the module's whole voice graph as
// ONE undo step, so the pill never flips itself and has no ButtonParameterAttachment (whose gesture would add a
// second, half undo step). Two things follow from that. onClick fires for a user click and ONLY for one, because the
// pill's state is set with dontSendNotification: a ButtonParameterAttachment sets it with sendNotificationSync, which
// runs onClick for every programmatic change too (undo restore, the AI, MIDI Learn, automation) and would propagate
// them. The pill follows the parameter through a plain ParameterAttachment (marshalled to the message thread), so a
// cancelled question leaves it as it was. Return/Space reach the same onClick through the button's own key handling.
void CardBody::installPolyPill(juce::ToggleButton& toggle, juce::AudioParameterBool& param,
                               juce::AudioProcessorGraph::NodeID node) {
    toggle.setClickingTogglesState(false);
    toggle.setTooltip("Play several notes at once. Switches every connected module in this track.");
    toggle.onClick = [host = host_.get(), card = juce::Component::SafePointer<juce::Component>(&host_->hostComponent()),
                      node, &param] {
        if (card != nullptr)
            host->polyPillClicked(node.uid != 0 ? node : host->ownNode(), !param.get());
    };
    auto* follow = new juce::ParameterAttachment(
        param, [&toggle](float value) { toggle.setToggleState(value >= 0.5f, juce::dontSendNotification); });
    paramAttachments_.add(follow);
    follow->sendInitialUpdate();
}

// The caption above a fader, switch or stepper: the parameter's display name, as a knob's.
juce::Label* CardBody::addCaption(CardBodyItem& item, juce::RangedAudioParameter& param,
                                  juce::Justification justification) {
    auto* label = new juce::Label(param.getName(100), item.captionText());
    nameRenamedCaption(*label, item, param);
    widgets_.add(label);
    label->setJustificationType(justification);
    host_->hostComponent().addAndMakeVisible(label);
    item.label = label;
    return label;
}

// Everything a knob has -- the sliders/sliderParams entry (Automate, value reflection, modulation-target
// lookup), MIDI Learn, the card gestures, the attachment and the ADSR display skew -- plus the default
// a Cmd-click or double-click returns to. The painter picks the look from the fader's size. A choice a layout
// draws as a fader is a stepped one: the attachment gives it the choice's integer steps, its value box the
// step's text, and its default is the choice's default.
void CardBody::createFader(CardBodyItem& item, juce::RangedAudioParameter& param) {
    const bool vertical = CardBodyItem::isVerticalFader(item.kind);
    // A vertical fader on the note-division choice is the length fader with the S | T | D picker under it.
    auto* divisions = dynamic_cast<juce::AudioParameterChoice*>(&param);
    const bool splitsFeel = vertical && divisions != nullptr && synth::ui::NoteLengthFader::suits(*divisions);
    auto* fader = splitsFeel ? new synth::ui::NoteLengthFader()
                             : new synth::ui::CardFader(vertical ? synth::ui::CardFader::Orientation::Vertical
                                                                 : synth::ui::CardFader::Orientation::Horizontal);
    widgets_.add(fader);
    fader->setComponentID(param.getName(100));
    host_->hostComponent().addAndMakeVisible(fader);
    host_->bindLearnableControl(*fader, &param, item.node);
    host_->wireKnobGestures(*fader, *fader, &param, item.node);
    sliderAttachments_.add(new juce::SliderParameterAttachment(param, *fader));
    fader->glideOnRestore(synth::ui::restoreGlideKey(*item.module, param));
    if (dynamic_cast<juce::AudioParameterFloat*>(&param) != nullptr)
        applyAdsrTimeSkew(*fader, param);
    applyLayoutRange(*fader, param, item.range);
    if (vertical) // 40 px wide: "1.00 s" would truncate, "1.00s" fits
        fader->useCompactValueText(param);
    if (const int index = macroIndexOf(param.paramID); index >= 0) {
        showBipolarValues(*fader, item, index);
        addPolarityChip(*fader, index, item.node);
    }
    if (auto* lengths = dynamic_cast<synth::ui::NoteLengthFader*>(fader)) {
        paramAttachments_.add(lengths->bindTo(*divisions, widgetsAlive_).release());
        host_->listenToMouse(*lengths, item.node, true); // a right click on the picker opens the control menu too
    }
    if (!splitsFeel) // the length fader keeps its own, in the feel it shows
        fader->setDoubleClickReturnValue(true, param.convertFrom0to1(param.getDefaultValue()));
    host_->addSlider(
        *fader, param,
        *addCaption(item, param, vertical ? juce::Justification::centred : juce::Justification::centredLeft),
        item.node);
    item.widget = fader;
}

// Bound through a plain ParameterAttachment: a pick is one complete gesture (one undo step), and a
// value from automation or undo moves the selection without notifying back.
void CardBody::createSegmented(CardBodyItem& item, juce::RangedAudioParameter& param) {
    auto* segmented = new synth::ui::CardSegmentedSwitch(param.getName(100), cardBodySegmentLabels(param));
    widgets_.add(segmented);
    segmented->setComponentID(param.getName(100));
    segmented->setTooltip(param.getName(100));
    // A parked cable's dot can sit on a segment (the Sampler's Mode row): the press passes to the card.
    segmented->setLabelClearRight((int)(synth::ui::kParkedEdgeMargin + ModuleComponent::kKnobLandingDotDiameter) + 4);
    segmented->declinesPress = [this, segmented](juce::Point<int> p) {
        return host_->parkedDotChannelAt(host_->hostComponent().getLocalPoint(segmented, p)).has_value();
    };
    host_->hostComponent().addAndMakeVisible(segmented);
    host_->bindLearnableControl(*segmented, &param, item.node);
    auto* attachment =
        paramAttachments_.add(new juce::ParameterAttachment(param, [segmented, alive = widgetsAlive_](float value) {
            if (*alive)
                segmented->setSelectedIndex(juce::roundToInt(value), juce::dontSendNotification);
        }));
    segmented->onChange = [attachment](int index) { attachment->setValueAsCompleteGesture((float)index); };
    attachment->sendInitialUpdate();
    addCaption(item, param, juce::Justification::centredLeft);
    item.widget = segmented;
}

// The card listens to the stepper and its buttons (a right click on either button opens the control
// menu: ModuleComponent::mouseDown resolves a registered ancestor).
void CardBody::createStepper(CardBodyItem& item, juce::AudioParameterInt& param) {
    auto* stepper = new synth::ui::CardStepper(param.getName(100));
    widgets_.add(stepper);
    stepper->setComponentID(param.getName(100));
    host_->hostComponent().addAndMakeVisible(stepper);
    host_->bindLearnableControl(*stepper, &param, item.node, true);
    auto* attachment =
        paramAttachments_.add(new juce::ParameterAttachment(param, [stepper, &param, alive = widgetsAlive_](float) {
            if (!*alive)
                return;
            stepper->setValue(param.get());
            stepper->setValueText(param.getCurrentValueAsText());
        }));
    synth::ui::bindStepperToParameter(*stepper, *attachment, param, widgetsAlive_);
    attachment->sendInitialUpdate();
    addCaption(item, param, juce::Justification::centredLeft);
    item.widget = stepper;
}

juce::Component* CardBody::findWidget(const juce::String& paramId) const {
    const int index = plan_.findParam(paramId);
    return index >= 0 ? plan_.items[(size_t)index].widget : nullptr;
}

juce::Component* CardBody::findWidget(const juce::String& paramId, const juce::String& faceNode) const {
    const int index = plan_.findParam(paramId, faceNode);
    return index >= 0 ? plan_.items[(size_t)index].widget : nullptr;
}

juce::Component* CardBody::findView(CardView view) const {
    for (const auto& item : plan_.items)
        if (item.kind == CardBodyItem::Kind::View && item.view == view)
            return item.widget;
    return nullptr;
}

void CardBody::setViewOpen(CardView view, bool open) {
    for (int i = 0; i < (int)plan_.items.size(); ++i) {
        auto& item = plan_.items[(size_t)i];
        if (item.kind != CardBodyItem::Kind::View || item.view != view)
            continue;
        item.open = open;
        if (item.widget == nullptr)
            continue;
        // The view fades and the card's height follows; neighbours make room once (CardBlockFade).
        viewFades_[(size_t)i].setShown(
            open, settlingFootprint_, [this] { host_->updateLayout(); }, [this] { host_->moduleResized(); });
    }
}

bool CardBody::isViewOpen(CardView view) const {
    for (const auto& item : plan_.items)
        if (item.kind == CardBodyItem::Kind::View && item.view == view)
            return item.open;
    return false;
}

ThresholdControlComponent* CardBody::getThresholdView() const {
    for (const auto& item : plan_.items)
        if (item.kind == CardBodyItem::Kind::View && item.view == CardView::Threshold)
            return dynamic_cast<ThresholdControlComponent*>(item.widget);
    return nullptr;
}

void CardBody::releaseViews(bool processorAlive) {
    for (auto& fade : viewFades_)
        fade.reset();
    // A view that holds a parameter attachment must not detach it from a parameter the graph already
    // freed (an undo or a teardown after the engine): it gives the binding up instead.
    if (!processorAlive)
        for (auto& item : plan_.items)
            if (item.kind == CardBodyItem::Kind::View)
                if (auto* threshold = dynamic_cast<ThresholdControlComponent*>(item.widget))
                    threshold->releaseParameterBinding();
    if (!processorAlive)
        for (auto& item : plan_.items)
            if (item.kind == CardBodyItem::Kind::View)
                if (auto* port = dynamic_cast<synth::ui::HardwarePortView*>(item.widget))
                    port->releaseModule();
    for (auto& item : plan_.items)
        if (item.kind == CardBodyItem::Kind::View)
            item.widget = nullptr;
    views_.clear();
}

// During an undo the graph may already have freed the processor and its parameters; detaching an
// attachment then touches freed memory, so they are released (leaked) instead. A leaked attachment can
// still deliver an update it had already queued, so the switch and stepper callbacks check widgetsAlive_
// before touching a widget that is about to be deleted.
void CardBody::releaseBindings(bool processorAlive) {
    *widgetsAlive_ = false;
    stopWatchingConditions(processorAlive);
    for (auto& entry : polarity_)
        entry.marks->release(processorAlive);
    if (processorAlive) {
        sliderAttachments_.clear();
        comboAttachments_.clear();
        buttonAttachments_.clear();
        paramAttachments_.clear();
        return;
    }
    while (sliderAttachments_.size() > 0)
        (void)sliderAttachments_.removeAndReturn(sliderAttachments_.size() - 1);
    while (comboAttachments_.size() > 0)
        (void)comboAttachments_.removeAndReturn(comboAttachments_.size() - 1);
    while (buttonAttachments_.size() > 0)
        (void)buttonAttachments_.removeAndReturn(buttonAttachments_.size() - 1);
    while (paramAttachments_.size() > 0)
        (void)paramAttachments_.removeAndReturn(paramAttachments_.size() - 1);
}

// ---- XY pad: one pad bound to two parameters (a Macros card's two knobs) ----
// It stands in for both knobs, so it carries what each carries: the value attachment, the MIDI Learn entry and the
// gesture brackets automation and undo hear.
namespace {

// A macro knob is a float 0..1; its position is the parameter's normalised value, so a pad maps it straight through.
float positionOf(const juce::RangedAudioParameter& param) { return param.getValue(); }

} // namespace

// The axes the pad names: each macro's own name, and whether the macro is bipolar (the pad then reads -1..1).
void CardBody::refreshXYPad(CardBodyItem& item) {
    auto* pad = dynamic_cast<synth::ui::CardXYPad*>(item.widget);
    const auto* macros = dynamic_cast<const MacroControlModule*>(item.module);
    if (pad == nullptr || item.param == nullptr || item.partner == nullptr)
        return;
    const int x = macroIndexOf(item.param->paramID);
    const int y = macroIndexOf(item.partner->paramID);
    if (macros != nullptr && x >= 0 && y >= 0)
        pad->setAxes({macros->getMacroName(x), macros->isBipolar(x)}, {macros->getMacroName(y), macros->isBipolar(y)});
    else
        pad->setAxes({item.param->getName(100), false}, {item.partner->getName(100), false});
}

// Two parameter attachments move the pad when a value changes (automation, undo, a cable, MIDI) without notifying
// back. A drag or key step is one gesture on both parameters, so automation records both and the card's undo
// recording (ModuleComponent::parameterGestureChanged) makes it one step.
void CardBody::createXYPad(CardBodyItem& item, juce::RangedAudioParameter& xParam, juce::RangedAudioParameter& yParam) {
    auto* pad = new synth::ui::CardXYPad();
    widgets_.add(pad);
    pad->setComponentID("XY pad");
    host_->hostComponent().addAndMakeVisible(pad);
    host_->bindLearnableControl(*pad, &xParam, item.node);
    host_->registerLearnable(*pad, &yParam, item.node);

    juce::Component::SafePointer<synth::ui::CardXYPad> safePad(pad);
    const auto alive = widgetsAlive_;
    const auto showValues = [safePad, alive, &xParam, &yParam] {
        if (*alive && safePad != nullptr)
            safePad->setValues(positionOf(xParam), positionOf(yParam));
    };
    auto* xAttachment =
        paramAttachments_.add(new juce::ParameterAttachment(xParam, [showValues](float) { showValues(); }));
    auto* yAttachment =
        paramAttachments_.add(new juce::ParameterAttachment(yParam, [showValues](float) { showValues(); }));
    xAttachment->sendInitialUpdate();
    yAttachment->sendInitialUpdate();

    pad->onGestureStart = [xAttachment, yAttachment] {
        xAttachment->beginGesture();
        yAttachment->beginGesture();
    };
    pad->onMoved = [xAttachment, yAttachment, &xParam, &yParam](float x, float y) {
        xAttachment->setValueAsPartOfGesture(xParam.convertFrom0to1(x));
        yAttachment->setValueAsPartOfGesture(yParam.convertFrom0to1(y));
    };
    pad->onGestureEnd = [xAttachment, yAttachment] {
        xAttachment->endGesture();
        yAttachment->endGesture();
    };
    pad->refusesEdit = [this] { return host_->refusesEdit(); };

    if (const int x = macroIndexOf(xParam.paramID); x >= 0)
        addPolarityChip(*pad, x, item.node);
    if (const int y = macroIndexOf(yParam.paramID); y >= 0)
        addPolarityChip(*pad, y, item.node, true);

    auto* label = addCaption(item, xParam, juce::Justification::centred);
    label->setTooltip(xParam.getName(100) + " and " + yParam.getName(100));
    item.widget = pad;
    refreshXYPad(item);
}

// ---- Button: a Macros knob as a switch ----
// Toggle: a click (or Space or Enter) flips the value between 0 and 1 as one complete gesture, one undo step.
// Momentary: the press opens a gesture and writes 1, the release writes 0 and closes it, so automation records the hold
// and undo sees one step (none when nothing changed). A bipolar macro's 0 and 1 are its -1 and +1. The value reaches
// the lit state through the attachment's callback, which a write of its own never calls.
void CardBody::createButton(CardBodyItem& item, juce::RangedAudioParameter& param) {
    auto* button = new synth::ui::CardButton();
    widgets_.add(button);
    button->setComponentID(param.getName(100));
    host_->hostComponent().addAndMakeVisible(button);
    host_->bindLearnableControl(*button, &param, item.node);
    button->setMomentary(item.momentary);
    button->setDisplayName(item.captionText());
    button->refusesEdit = [this] { return host_->refusesEdit(); };

    juce::Component::SafePointer<synth::ui::CardButton> safeButton(button);
    const auto alive = widgetsAlive_;
    auto* attachment = paramAttachments_.add(new juce::ParameterAttachment(param, [safeButton, alive](float value) {
        if (*alive && safeButton != nullptr)
            safeButton->setLit(value >= 0.5f);
    }));
    attachment->sendInitialUpdate();
    if (item.momentary) {
        button->onPress = [attachment, &param] {
            attachment->beginGesture();
            attachment->setValueAsPartOfGesture(param.convertFrom0to1(1.0f));
        };
        button->onRelease = [attachment, &param] {
            attachment->setValueAsPartOfGesture(param.convertFrom0to1(0.0f));
            attachment->endGesture();
        };
    } else {
        button->onClick = [attachment, &param, safeButton] {
            if (safeButton != nullptr)
                attachment->setValueAsCompleteGesture(
                    param.convertFrom0to1(safeButton->getToggleState() ? 1.0f : 0.0f));
        };
    }
    addCaption(item, param, juce::Justification::centred);
    item.widget = button;
}

std::optional<std::pair<juce::RangedAudioParameter*, juce::RangedAudioParameter*>>
CardBody::xyPadParams(const juce::Component& widget) const {
    for (const auto& item : plan_.items)
        if (item.kind == CardBodyItem::Kind::XYPad && item.widget == &widget)
            return std::pair{item.param, item.partner};
    return std::nullopt;
}

std::optional<CardBodyItem::LaneSpot> CardBody::laneSpotOf(const juce::Component* component) const {
    for (const auto* c = component; c != nullptr && c != &host_->hostComponent(); c = c->getParentComponent())
        for (const auto& item : plan_.items)
            if (item.laneSpot.lane >= 0 && c == item.widget)
                return item.laneSpot;
    return std::nullopt;
}

std::optional<juce::Range<int>> cardBodyModeRowBand(const CardBody& body) {
    const auto& plan = body.getPlan();
    if (plan.modeRowTop < 0)
        return std::nullopt;
    return juce::Range<int>(plan.modeRowTop, plan.modeRowBottom);
}

std::optional<CardLaneStop> cardBodyLaneStopOf(const CardBody& body, const juce::Component* component) {
    const auto spot = body.laneSpotOf(component);
    if (!spot)
        return std::nullopt;
    bool sync = false;
    for (const auto& item : body.getPlan().items)
        sync = sync || (item.sync && item.widget != nullptr && item.widget == component);
    return CardLaneStop{spot->lane, spot->column, spot->row, spot->gridX, spot->gridY, sync, spot->feelCell};
}

bool cardBodyIsStaleFor(const CardBody& body, const juce::AudioProcessorGraph::Node& node) {
    return body.isStaleFor(node);
}

juce::Component* cardBodyViewOf(const CardBody& body, CardView view) { return body.findView(view); }

} // namespace synth
