// CardBodyPlan.cpp -- what a card body shows and where: the parameter widgets a module gets (with the
// skip rules for parameters edited somewhere else on the card), and their placement from the resolved
// layout or, without one, the automatic layout that reproduces the generic card: sections (the footer
// last), swap groups and code dim rules. Conditions are read in CardBodyConditions.cpp.
// docs/layout/module-card-layout.md#rendering.
#include "CardBodyPlan.h"
#include "CardBodyGeometry.h"
#include "CardBodyLaneTitle.h"
#include "CardBodyViews.h"
#include "CardItemKey.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/ExternalMidiModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/MidiKeyboardModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/PitchKey/PitchKeySwitch.h"
#include "Modules/Sequencer/SequencerModuleBase.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/CardWidgets/NoteLengthSteps.h"
#include <set>

namespace synth {

namespace {

ModuleType typeOf(juce::AudioProcessor& module) {
    if (auto* mb = dynamic_cast<ModuleBase*>(&module))
        return mb->getModuleType();
    return ModuleType::Oscillator;
}

bool isAdsr(juce::AudioProcessor& module) { return typeOf(module) == ModuleType::ADSR; }

bool isSequencer(juce::AudioProcessor& module) { return dynamic_cast<SequencerModuleBase*>(&module) != nullptr; }

bool isPitchKeyParam(juce::AudioProcessor& module, const juce::String& id) {
    const auto* base = dynamic_cast<const ModuleBase*>(&module);
    return base != nullptr && base->getPitchKey() != nullptr &&
           (id == pitch_key_ids::kSwitch || id == pitch_key_ids::kFollow || id == pitch_key_ids::kRoot ||
            id == pitch_key_ids::kScale || id == pitch_key_ids::kCustomMask);
}

// Parameters with no widget of their own. bypassed/muted/dualIO are the header buttons. The ADSR's
// three curve amounts are edited on the envelope graph's bend handles, and the Wavetable's Table choice
// by the card's chrome beside the display it selects. A Drum Kit's pads area edits every one of its parameters but
// the master Level. A sequencer's Scale and Follow Song Key are set by its Key
// field, which stands in Key's cell, so a layout naming Key (a saved one too) still gets the whole key. A parameter a
// registered view edits (the Threshold slider inside the Threshold view) gets no knob either. The Parametric EQ's band
// parameters are bound by the card's selected-band row, one band at a time. The ADSR's tempoSync and
// four note divisions are ordinary items: a layout swaps each division in for its time with a condition
// on tempoSync (one mechanism, the layout's), and the automatic layout shows them as plain controls.
bool isEditedElsewhere(juce::AudioProcessor& module, const juce::RangedAudioParameter& param) {
    const auto& id = param.paramID;
    if (dynamic_cast<const juce::AudioParameterBool*>(&param) != nullptr &&
        (id == "bypassed" || id == "muted" || id == "dualIO"))
        return true;
    if (MacroControlModule::isBipolarParamId(id) && dynamic_cast<const MacroControlModule*>(&module) != nullptr)
        return true; // each Macros knob's polarity is set in Edit Layout's per-control panel
    if ((id == "morph3d" || id == "morph4d" || id == "morph5d" || id == "morph6d") &&
        (typeOf(module) == ModuleType::Filter || typeOf(module) == ModuleType::LFO))
        return true; // the 3D and + pills of the morph map's card section
    if (isAdsr(module)) {
        if (id == "attackCurve" || id == "decayCurve" || id == "releaseCurve")
            return true;
    }
    if (typeOf(module) == ModuleType::DrumKit && id != "level")
        return true;
    if (const auto* base = dynamic_cast<const ModuleBase*>(&module);
        base != nullptr && (!base->isParameterExposed(id) || base->isSnapParam(id)))
        return true; // kept and saved, but offered on no surface; or the snapshots panel's own (Snap X, Y, Z, 3D)
    if (typeOf(module) == ModuleType::ParametricEQ && id.startsWith("band"))
        return true; // 24 bands: the card's selected-band row binds its three knobs, toggle and type to one at a time
    if (typeOf(module) == ModuleType::Wavetable && id == "table")
        return true;
    if (typeOf(module) == ModuleType::Sampler && (id == "start" || id == "end"))
        return true; // the handles on the waveform edit them
    if (isSequencer(module) && (id == sequencer_ids::kScale || id == sequencer_ids::kFollowSongKey))
        return true;
    if (id != pitch_key_ids::kSwitch && isPitchKeyParam(module, id))
        return true; // the Song key switch's picker sets the key behind it
    if (const auto* threshold = findCardViewFactory(CardView::Threshold);
        threshold != nullptr && cardViewAvailableFor(CardView::Threshold, module))
        return id.isNotEmpty() && id == threshold->ownedParamId(module);
    return false;
}

// A segmented switch shows every value at once, so it only suits a few short ones; longer lists stay
// a combo.
constexpr int kMaxSegments = 6;
constexpr int kMaxSegmentChars = 10;

bool isBool(const juce::RangedAudioParameter& param) {
    return dynamic_cast<const juce::AudioParameterBool*>(&param) != nullptr;
}

// A bool is a switch only when its module names its two states (the ADSR's Tempo Sync reads "Time" and
// "Tempo"): a plain "Off" and "On" is what a toggle already says, so it stays a toggle.
bool statesAreNamed(const juce::StringArray& values) {
    return !(values[0].equalsIgnoreCase("Off") && values[1].equalsIgnoreCase("On"));
}

bool suitsSegmented(const juce::RangedAudioParameter& param) {
    const auto values = cardBodySegmentLabels(param);
    if (isBool(param) && !(values.size() == 2 && statesAreNamed(values)))
        return false;
    if (values.size() < 2 || values.size() > kMaxSegments)
        return false;
    for (const auto& value : values)
        if (value.length() > kMaxSegmentChars)
            return false;
    return true;
}

// A widget kind per JUCE parameter type, exactly as the generic card always chose: a choice is a combo,
// a float or int a knob, a bool a toggle. Anything else gets no widget.
std::optional<CardBodyItem::Kind> kindFor(const juce::RangedAudioParameter& param) {
    if (dynamic_cast<const juce::AudioParameterChoice*>(&param) != nullptr)
        return CardBodyItem::Kind::Choice;
    if (dynamic_cast<const juce::AudioParameterFloat*>(&param) != nullptr ||
        dynamic_cast<const juce::AudioParameterInt*>(&param) != nullptr)
        return CardBodyItem::Kind::Knob;
    if (dynamic_cast<const juce::AudioParameterBool*>(&param) != nullptr)
        return CardBodyItem::Kind::Toggle;
    return std::nullopt;
}

void addParameterItems(juce::AudioProcessor& module, CardBodyPlan& plan) {
    for (auto* base : module.getParameters()) {
        auto* param = dynamic_cast<juce::RangedAudioParameter*>(base);
        if (param == nullptr || isEditedElsewhere(module, *param))
            continue;
        if (const auto kind = kindFor(*param)) {
            CardBodyItem item;
            item.kind = *kind;
            item.param = param;
            item.module = &module;
            item.keyField = isSequencer(module) && param->paramID == sequencer_ids::kScaleRoot;
            item.pitchKey = param->paramID == pitch_key_ids::kSwitch && isPitchKeyParam(module, param->paramID);
            plan.items.push_back(item);
        }
    }
}

int addViewItem(juce::AudioProcessor& module, CardView view, CardBodyPlan& plan) {
    if (!cardViewAvailableFor(view, module))
        return -1;
    for (int i = 0; i < (int)plan.items.size(); ++i)
        if (plan.items[(size_t)i].kind == CardBodyItem::Kind::View && plan.items[(size_t)i].view == view)
            return -1; // a view shows once
    CardBodyItem item;
    item.kind = CardBodyItem::Kind::View;
    item.view = view;
    plan.items.push_back(item);
    return (int)plan.items.size() - 1;
}

// One grid section: every combo, then every toggle, then the Threshold view, then every knob, each
// group in declaration order -- the generic card exactly.
void placeAutomatically(juce::AudioProcessor& module, CardBodyPlan& plan) {
    CardBodyPlan::Section section;
    const int paramCount = (int)plan.items.size();
    for (auto kind : {CardBodyItem::Kind::Choice, CardBodyItem::Kind::Toggle}) {
        for (int i = 0; i < paramCount; ++i)
            if (plan.items[(size_t)i].kind == kind)
                section.items.push_back(i);
    }
    if (const int view = addViewItem(module, CardView::Threshold, plan); view >= 0)
        section.items.push_back(view);
    for (int i = 0; i < paramCount; ++i)
        if (plan.items[(size_t)i].kind == CardBodyItem::Kind::Knob)
            section.items.push_back(i);
    for (int index : section.items)
        plan.items[(size_t)index].section = 0;
    // The Parametric EQ card lays its Mix, Pan and Output out itself as an Out lane: the small dials.
    if (typeOf(module) == ModuleType::ParametricEQ)
        for (int index : section.items)
            plan.items[(size_t)index].small = plan.items[(size_t)index].kind == CardBodyItem::Kind::Knob;
    plan.sections.push_back(std::move(section));
}

// The height a kind's cell takes in its run (caption included): a swap group takes its tallest
// member's run, so every member fits the one cell whichever is shown.
int cellHeight(CardBodyItem::Kind kind) {
    using Kind = CardBodyItem::Kind;
    switch (kind) {
    case Kind::FaderV:
        return cardbody::kLabelHeight + cardbody::kFaderVHeight;
    case Kind::FaderVLong:
        return cardbody::kLabelHeight + cardbody::kFaderVLongHeight;
    case Kind::XYPad:
        return cardbody::kLabelHeight + cardbody::kXYPadHeight;
    case Kind::Button:
        return cardbody::kLabelHeight + cardbody::kButtonHeight;
    case Kind::KnobLarge:
        return cardbody::kLabelHeight + cardbody::kKnobLargeHeight;
    case Kind::Knob:
        return cardbody::kLabelHeight + cardbody::kKnobHeight;
    case Kind::FaderH:
        return cardbody::kLabelHeight + cardbody::kFaderHHeight;
    case Kind::Choice:
    case Kind::Segmented:
    case Kind::Stepper:
        return cardbody::kLabelHeight + cardbody::kRowHeight;
    case Kind::Toggle:
        return cardbody::kRowHeight;
    case Kind::View:
        return 0;
    }
    return 0;
}

// A footer is one compact row: a toggle is a pill, anything continuous a horizontal fader.
void applyFooterKind(CardBodyItem& item) {
    if (item.kind == CardBodyItem::Kind::Toggle)
        item.pill = true;
    else if (isContinuousKind(item.kind))
        item.kind = CardBodyItem::Kind::FaderH;
}

// Placement state while one section is read: consecutive `show` items testing the same parameter join
// one swap group.
struct SectionPlacer {
    CardBodyPlan& plan;
    CardBodyPlan::Section& section;
    int sectionIndex;
    juce::String openGroupParam; // the condition parameter of the group still open, or empty

    // True when a member of the open group already shows under `source`'s own condition: two members
    // that show together are not alternatives for one cell, so `source` starts the next group (the ADSR's
    // four time/division pairs, all testing tempoSync, are four groups).
    bool repeatsMember(const CardParamItem& source) const {
        for (int member : plan.swapGroups.back().members) {
            const auto& when = plan.items[(size_t)member].when;
            if (when.has_value() && when->is == source.when->is)
                return true;
        }
        return false;
    }

    void place(int index, const CardParamItem& source) {
        auto& planned = plan.items[(size_t)index];
        planned.section = sectionIndex;
        planned.when = source.when;
        planned.at = source.at;
        planned.nudge = source.nudge;
        planned.range = source.range;
        planned.momentary = source.momentary;
        planned.span = juce::jlimit(1, 6, source.span);
        if (source.at && !section.footer)
            section.freeform = true;
        if (section.footer)
            applyFooterKind(planned);
        else if ((section.row || section.lane || section.mode) && planned.kind == CardBodyItem::Kind::Toggle)
            planned.pill = true;
        planned.small = (section.outLane || section.smallKnobs) && planned.kind == CardBodyItem::Kind::Knob;
        planned.underColumns = section.lane && !section.outLane && source.underColumns;
        section.items.push_back(index);
        if (!source.when.has_value() || source.when->effect != CardConditionEffect::Show) {
            openGroupParam.clear();
            return;
        }
        // Two members' conditions on a parameter of the same id are not one test.
        const auto groupKey =
            (plan.face ? source.node.value_or(juce::String()) + "/" : juce::String()) + source.when->param;
        if (openGroupParam.isEmpty() || openGroupParam != groupKey || repeatsMember(source)) {
            plan.swapGroups.push_back({});
            openGroupParam = groupKey;
        }
        auto& group = plan.swapGroups.back();
        group.members.push_back(index);
        group.span = std::max(group.span, juce::jlimit(1, 6, source.span));
        if (group.members.size() == 1 || cellHeight(planned.kind) > cellHeight(group.cellKind))
            group.cellKind = planned.kind;
        planned.swapGroup = (int)plan.swapGroups.size() - 1;
    }
};

// True when the two sections are alternatives: both shown by tests of one parameter, for values they do not share.
bool areAlternatives(const CardBodyPlan::Section& a, const CardBodyPlan::Section& b) {
    if (!a.visibleWhen.has_value() || !b.visibleWhen.has_value() || a.footer || b.footer)
        return false;
    const auto& x = *a.visibleWhen;
    const auto& y = *b.visibleWhen;
    if (x.param != y.param || x.effect != CardConditionEffect::Show || y.effect != CardConditionEffect::Show)
        return false;
    for (const auto& value : x.is)
        if (y.is.contains(value))
            return false;
    return true;
}

} // namespace

// The one rule for "a Choice may draw as a stepped fader" (vertical, long or horizontal). The plan (kindOf and
// settleSwapFaders) and the editor's panel (readControlOptions, which appends the fader widgets to the item's widget
// choices) both ask it, so the panel never offers what the card cannot draw nor hides what it can. A Choice
// qualifies in a section that is one look of an alternative group, and as a member of a swap group whose other
// member is a vertical fader (a Shared ADSR's division beside its time). A further case extends this one function;
// do not add a parallel check.
bool steppedFaderAllowed(const juce::RangedAudioParameter& param, bool sectionIsLook, bool swapsWithVerticalFader) {
    return (sectionIsLook || swapsWithVerticalFader) &&
           dynamic_cast<const juce::AudioParameterChoice*>(&param) != nullptr;
}

namespace {

// The kind a layout item asks for: its widget, with a choice in a look of an alternative group allowed to be a
// stepped fader (a fader on a choice anywhere else falls back).
CardBodyItem::Kind kindOf(const CardBodyItem& planned, const CardParamItem& p, const CardBodyPlan::Section& section) {
    // A saved layout from before the count was a stepper leaves its widget unset: the count still draws as the
    // stepper. A widget the user chose on purpose (a knob) is kept.
    const auto widget =
        p.widget == CardWidget::Auto && planned.param->paramID == "macroCount" ? CardWidget::Stepper : p.widget;
    auto kind = cardBodyKindFor(*planned.param, widget).value_or(planned.kind);
    if ((p.widget == CardWidget::FaderV || p.widget == CardWidget::FaderVLong || p.widget == CardWidget::FaderH) &&
        kind == CardBodyItem::Kind::Choice &&
        steppedFaderAllowed(*planned.param, section.visibleWhen.has_value(), false))
        kind = p.widget == CardWidget::FaderV       ? CardBodyItem::Kind::FaderV
               : p.widget == CardWidget::FaderVLong ? CardBodyItem::Kind::FaderVLong
                                                    : CardBodyItem::Kind::FaderH;
    // A pad needs its partner, which only placeItem binds; any other path draws the knob.
    return kind == CardBodyItem::Kind::XYPad ? CardBodyItem::Kind::Knob : kind;
}

// A parameter named again in the other look of an alternative group stands in both looks, each at its own place.
// A copy that is drawn the same (kind, caption, range) shares the one widget; one that differs is its own item
// with the same parameter, so each look draws its own copy's style.
void placeAlternate(CardBodyPlan& plan, int index, const CardParamItem& source, int sectionIndex) {
    const auto primary = plan.items[(size_t)index];
    if (primary.section < 0 || primary.section == sectionIndex || plan.sections[(size_t)sectionIndex].footer ||
        !areAlternatives(plan.sections[(size_t)primary.section], plan.sections[(size_t)sectionIndex]))
        return;
    for (const auto& placement : primary.alsoIn)
        if (placement.section == sectionIndex)
            return;
    for (const auto& other : plan.items)
        if (other.param == primary.param && other.section == sectionIndex)
            return;
    auto& section = plan.sections[(size_t)sectionIndex];
    const auto kind = kindOf(primary, source, section);
    std::optional<juce::String> caption;
    if (source.label.has_value() && source.label->trim().isNotEmpty())
        caption = source.label->trim();
    if (kind == primary.kind && caption == primary.caption && source.range == primary.range) {
        plan.items[(size_t)index].alsoIn.push_back({sectionIndex, source.at, source.nudge});
        section.items.push_back(index);
    } else {
        CardBodyItem twin = primary;
        twin.alsoIn.clear();
        twin.swapGroup = -1;
        twin.kind = kind;
        twin.caption = caption;
        twin.range = source.range;
        twin.section = sectionIndex;
        twin.at = source.at;
        twin.nudge = source.nudge;
        twin.when = source.when;
        plan.items.push_back(twin);
        section.items.push_back((int)plan.items.size() - 1);
    }
    if (source.at)
        section.freeform = true;
}

// The item a layout item names: by parameter id in a single module's plan, by member node and parameter id in a
// face's (two members can both have "cutoff").
int findItem(const CardBodyPlan& plan, const CardParamItem& source, const juce::String& paramId) {
    return plan.face ? plan.findParam(paramId, source.node.value_or(juce::String())) : plan.findParam(paramId);
}

// An XY pad item draws a pad when its partner exists, is not the pad's own parameter and is not drawn anywhere else;
// the partner then stands in the pad (no cell, no More-row entry of its own). Any other pad item draws a knob.
void bindXYPartner(CardBodyPlan& plan, int index, const CardParamItem& source, std::set<int>& named) {
    const int partner = source.yParamId.has_value() ? findItem(plan, source, *source.yParamId) : -1;
    if (partner < 0 || partner == index || named.count(partner) > 0 || plan.items[(size_t)partner].section >= 0 ||
        plan.items[(size_t)partner].kind != CardBodyItem::Kind::Knob)
        return;
    plan.items[(size_t)index].kind = CardBodyItem::Kind::XYPad;
    plan.items[(size_t)index].partner = plan.items[(size_t)partner].param;
    plan.items[(size_t)partner].consumed = true;
    named.insert(partner);
}

// One layout item: a parameter (its widget, caption, and place unless hidden) or a view. An id the
// module does not have, or one named a second time (but in an alternative look), is ignored.
void placeItem(juce::AudioProcessor* module, const CardLayout& layout, const CardItem& item, SectionPlacer& placer,
               std::set<int>& named) {
    auto& plan = placer.plan;
    if (const auto* p = std::get_if<CardParamItem>(&item)) {
        const int index = findItem(plan, *p, p->paramId);
        if (index < 0)
            return;
        if (!named.insert(index).second) {
            if (!layout.hidden.contains(p->paramId))
                placeAlternate(plan, index, *p, placer.sectionIndex);
            return;
        }
        // The widget applies to a hidden parameter too: it shows that way in the More row.
        auto& planned = plan.items[(size_t)index];
        planned.kind = kindOf(planned, *p, placer.section);
        planned.widgetAsked = p->widget;
        planned.sync = p->widget == CardWidget::Sync && planned.kind == CardBodyItem::Kind::Toggle;
        if (p->label.has_value() && p->label->trim().isNotEmpty())
            planned.caption = p->label->trim();
        if (!layout.hidden.contains(p->paramId)) {
            if (p->widget == CardWidget::XYPad && planned.kind == CardBodyItem::Kind::Knob)
                bindXYPartner(plan, index, *p, named);
            placer.place(index, *p);
        } else
            named.erase(index);
    } else if (const auto* v = std::get_if<CardViewItem>(&item)) {
        placer.openGroupParam.clear();
        if (const int view = module != nullptr ? addViewItem(*module, v->view, plan) : -1; view >= 0) {
            plan.items[(size_t)view].open = v->open;
            plan.items[(size_t)view].at = v->at;
            if (v->at && !placer.section.footer)
                placer.section.freeform = true;
            plan.items[(size_t)view].section = placer.sectionIndex;
            placer.section.items.push_back(view);
        }
    }
}

// The Poly toggle is card chrome on a card with a footer: unless the layout places or hides it, it
// joins the footer row instead of the More row.
void placePolyInFooter(const CardLayout& layout, CardBodyPlan& plan, const std::set<int>& named) {
    if (plan.face)
        return;
    const int poly = plan.findParam("poly");
    if (poly < 0 || named.count(poly) > 0 || layout.hidden.contains("poly"))
        return;
    for (int s = 0; s < (int)plan.sections.size(); ++s) {
        auto& section = plan.sections[(size_t)s];
        if (!section.footer)
            continue;
        SectionPlacer placer{plan, section, s, {}};
        placer.place(poly, CardParamItem{});
        return;
    }
}

// A Sync button sits at the end of the caption of the control after it in its section: that control (or the first
// member of the swap group it belongs to) is the button's host, once per section that lists the button.
void bindSyncHosts(CardBodyPlan& plan) {
    for (const auto& section : plan.sections) {
        for (size_t at = 0; at < section.items.size(); ++at) {
            auto& button = plan.items[(size_t)section.items[at]];
            if (!button.sync)
                continue;
            for (size_t next = at + 1; next < section.items.size(); ++next) {
                const auto& host = plan.items[(size_t)section.items[next]];
                if (host.sync || host.consumed || host.kind == CardBodyItem::Kind::View)
                    continue;
                button.syncHosts.push_back(section.items[next]);
                break;
            }
        }
    }
}

// The Song key switch is part of the pitch control: it stands on the title of whichever lane holds that control, so a
// layout saved before the switch existed has it too. With no title to stand on (or a Sync button already there) it is
// an ordinary control: where the layout names it, else in the More row.
void attachPitchKey(CardBodyPlan& plan) {
    const auto at = std::find_if(plan.items.begin(), plan.items.end(), [](const auto& item) { return item.pitchKey; });
    if (at == plan.items.end())
        return;
    const int index = (int)(at - plan.items.begin());
    const int pitch = plan.findParam(dynamic_cast<ModuleBase&>(*at->module).getPitchKey()->pitchParamId());
    const int home = pitch >= 0 ? plan.items[(size_t)pitch].section : -1;
    if (home < 0 || !plan.sections[(size_t)home].lane || !plan.sections[(size_t)home].hasHeader() ||
        cardbody::laneTitleSyncOf(plan, home) >= 0)
        return;
    if (at->section >= 0) {
        auto& cells = plan.sections[(size_t)at->section].items;
        cells.erase(std::remove(cells.begin(), cells.end(), index), cells.end());
    }
    at->section = home;
    plan.sections[(size_t)home].titlePitchKey = index;
}

// A Choice in a swap group beside a vertical fader (the Shared ADSR's division in its time's cell) draws as a stepped
// fader of its own, whatever the layout's widget says short of an explicit Menu: the Tempo look is then the same
// faders as the Separate look. Decided from the group, so a layout saved with Auto divisions gets them too.
void settleSwapFaders(CardBodyPlan& plan) {
    for (const auto& group : plan.swapGroups) {
        const bool fader = std::any_of(group.members.begin(), group.members.end(), [&](int member) {
            const auto& item = plan.items[(size_t)member];
            return CardBodyItem::isVerticalFader(item.kind) &&
                   dynamic_cast<const juce::AudioParameterChoice*>(item.param) == nullptr;
        });
        for (int member : group.members) {
            auto& item = plan.items[(size_t)member];
            const auto asked = item.widgetAsked;
            const bool wantsFader = asked == CardWidget::Auto || asked == CardWidget::FaderV ||
                                    asked == CardWidget::FaderVLong || asked == CardWidget::FaderH;
            if (item.kind != CardBodyItem::Kind::Choice || !wantsFader || item.param == nullptr ||
                !steppedFaderAllowed(*item.param, false, fader))
                continue;
            item.kind = asked == CardWidget::FaderVLong ? CardBodyItem::Kind::FaderVLong
                        : asked == CardWidget::FaderH   ? CardBodyItem::Kind::FaderH
                                                        : CardBodyItem::Kind::FaderV;
        }
    }
}

// Consecutive sections that are alternatives of each other take one area (CardBodyPlan::AltGroup).
void groupAlternatives(CardBodyPlan& plan) {
    const int count = (int)plan.sections.size();
    for (int s = 0; s < count;) {
        int end = s + 1;
        while (end < count && plan.sections[(size_t)end].tabGroup < 0 &&
               areAlternatives(plan.sections[(size_t)s], plan.sections[(size_t)end]))
            ++end;
        if (end - s >= 2 && plan.sections[(size_t)s].tabGroup < 0) {
            CardBodyPlan::AltGroup group;
            for (int i = s; i < end; ++i) {
                plan.sections[(size_t)i].altGroup = (int)plan.altGroups.size();
                group.sections.push_back(i);
            }
            plan.altGroups.push_back(std::move(group));
        }
        s = end;
    }
}

// A `tab` section joins the tab group the section before it opened, or opens one; any other section
// ends the run. The footer is never a tab.
void joinTabGroup(const CardSection& source, CardBodyPlan& plan) {
    auto& section = plan.sections.back();
    const int index = (int)plan.sections.size() - 1;
    if (source.presentation != CardPresentation::Tab || section.footer)
        return;
    const bool continues = index > 0 && plan.sections[(size_t)index - 1].tabGroup >= 0;
    if (!continues)
        plan.tabGroups.push_back({});
    section.tabGroup = (int)plan.tabGroups.size() - 1;
    plan.tabGroups.back().sections.push_back(index);
}

// Sections in layout order, except that a footer section (CardSection::kFooterId) always comes last,
// wherever the layout lists it. A parameter listed in `hidden`, named nowhere, or named a second time
// goes to the More row.
void placeFromLayout(juce::AudioProcessor* module, const CardLayout& layout, CardBodyPlan& plan) {
    std::vector<const CardSection*> order;
    for (const auto& source : layout.sections)
        if (source.id != CardSection::kFooterId)
            order.push_back(&source);
    for (const auto& source : layout.sections)
        if (source.id == CardSection::kFooterId)
            order.push_back(&source);

    const bool hasLanes = std::any_of(order.begin(), order.end(), [](const CardSection* source) {
        return source->presentation == CardPresentation::Lane && source->id != CardSection::kFooterId;
    });
    std::set<int> named;
    for (const auto* source : order) {
        CardBodyPlan::Section section;
        section.id = source->id;
        section.columns = juce::jlimit(1, 8, source->columns);
        section.title = source->title;
        section.visibleWhen = source->visibleWhen;
        section.footer = source->id == CardSection::kFooterId;
        section.row = source->presentation == CardPresentation::Row && !section.footer;
        section.flow = section.row ? source->flow : CardRowFlow::Packed;
        section.lane = source->presentation == CardPresentation::Lane && !section.footer;
        section.outLane = section.lane && source->id == CardSection::kOutLaneId;
        section.smallKnobs = section.lane && !section.outLane && source->smallKnobs;
        section.mode =
            hasLanes && source->id == CardSection::kModeRowId && source->presentation == CardPresentation::Grid;
        plan.sections.push_back(std::move(section));
        joinTabGroup(*source, plan);
        const int sectionIndex = (int)plan.sections.size() - 1;
        SectionPlacer placer{plan, plan.sections.back(), sectionIndex, {}};
        for (const auto& item : source->items)
            placeItem(module, layout, item, placer, named);
    }
    placePolyInFooter(layout, plan, named);
    settleSwapFaders(plan);
    groupAlternatives(plan);
    bindSyncHosts(plan);
    attachPitchKey(plan);
    for (int i = 0; i < (int)plan.items.size(); ++i)
        if (plan.items[(size_t)i].kind != CardBodyItem::Kind::View && named.count(i) == 0 &&
            plan.items[(size_t)i].section < 0 && !plan.items[(size_t)i].consumed)
            plan.more.push_back(i);
}

void bindDimRules(juce::AudioProcessor& module, const std::vector<CardDimRule>& rules, CardBodyPlan& plan) {
    for (const auto& rule : rules) {
        const int index = plan.findParam(rule.paramId);
        if (index < 0 || !rule.dims)
            continue;
        CardBodyPlan::DimRule bound;
        bound.item = index;
        bound.dims = rule.dims;
        bound.hides = rule.hides;
        bound.collapses = rule.hides && rule.collapses;
        plan.items[(size_t)index].collapses = bound.collapses;
        bound.disabledHint = rule.disabledHint;
        for (const auto& id : rule.watched)
            if (auto* param = findParameterByID(&module, id))
                bound.watched.push_back(param);
        plan.dimRules.push_back(std::move(bound));
    }
}

// Whether a module's first output jack carries its right leg too: a split jack never does (Audio R has its own), a
// joined two-leg jack does (a mono-mode Oscillator or Wavetable, a Channel Strip), a joined left-only jack does not.
bool firstOutputJackOwnsRightLeg(const ModuleBase& mb) {
    const int right = mb.rightAudioLegChannel();
    for (const auto& t : mb.getJackTargets(0, /*isInput*/ false))
        for (int v = 0; v < t.voiceSpan; ++v)
            if (right > 0 && t.rawHeadChannel + v * t.rawStride == right)
                return true;
    return false;
}

// Pan, and the Oscillator and Wavetable unison Width, do nothing while a split-block module's Left/Right jacks are
// joined into a jack that carries only the left leg (a Filter, a VCA, a poly Oscillator or Wavetable). A mono-mode
// Oscillator or Wavetable's joined jack owns both legs, so both knobs stay live there. The rules describe the module,
// so they apply to every layout.
std::vector<CardDimRule> joinedJackRules(juce::AudioProcessor& module) {
    auto* base = dynamic_cast<ModuleBase*>(&module);
    if (base == nullptr || !base->hasSplitBlockStereo())
        return {};
    const auto joined = [](juce::AudioProcessor& m) {
        auto* mb = dynamic_cast<ModuleBase*>(&m);
        return mb != nullptr && mb->hasSplitBlockStereo() && !mb->isDualIO() && !firstOutputJackOwnsRightLeg(*mb);
    };
    CardDimRule pan{"pan", {"dualIO", "poly"}, joined};
    pan.disabledHint = "Split the Left/Right jacks to pan";
    CardDimRule width{"width", {"dualIO", "poly"}, joined};
    width.disabledHint = "Split the Left/Right jacks to spread the voices";
    return {pan, width};
}

// The Macros knobs above the Controllers count are not on the card, and take no cell, so a layout keeps its place for
// them and growing the count brings them back in order. The rules describe the module, so they apply to every layout.
std::vector<CardDimRule> macroCountRules(juce::AudioProcessor& module) {
    if (dynamic_cast<MacroControlModule*>(&module) == nullptr)
        return {};
    std::vector<CardDimRule> rules;
    for (int i = 0; i < MacroControlModule::kMaxMacros; ++i) {
        CardDimRule rule{"macro" + juce::String(i + 1), {"macroCount"}, [i](juce::AudioProcessor& m) {
                             const auto* macros = dynamic_cast<MacroControlModule*>(&m);
                             return macros != nullptr && i >= macros->getMacroCount();
                         }};
        rule.hides = true;
        rule.collapses = true;
        rules.push_back(std::move(rule));
    }
    return rules;
}

} // namespace

CardBodyPlan CardBodyPlan::forModule(juce::AudioProcessor& module, const std::optional<CardLayout>& layout,
                                     const std::vector<CardDimRule>& dimRules) {
    CardBodyPlan plan;
    addParameterItems(module, plan);
    if (layout.has_value() && !layout->sections.empty() && cardBodyLayoutIsDataDriven(module)) {
        placeFromLayout(&module, *layout, plan);
        bindDimRules(module, dimRules, plan);
        bindDimRules(module, joinedJackRules(module), plan);
        bindDimRules(module, macroCountRules(module), plan);
        plan.evaluateConditions(module);
    } else {
        placeAutomatically(module, plan);
        if (dynamic_cast<MacroControlModule*>(&module) != nullptr) {
            bindDimRules(module, macroCountRules(module), plan);
            plan.evaluateConditions(module);
        }
    }
    applyMacroNames(module, plan);
    return plan;
}

// One face item for a layout param item: nothing for one without a node, one that does not resolve, or one the face
// already lists (the first wins). The widget kind is the parameter's own until the layout's widget is applied.
static bool addFaceItem(CardBodyPlan& plan, const CardParamItem& source, const FaceParamResolver& resolve) {
    if (!source.node.has_value() || !resolve || plan.findParam(source.paramId, *source.node) >= 0)
        return false;
    const auto found = resolve(*source.node, source.paramId);
    if (found.module == nullptr || found.param == nullptr)
        return false;
    const auto kind = kindFor(*found.param);
    if (!kind.has_value())
        return false;
    CardBodyItem item;
    item.kind = *kind;
    item.param = found.param;
    item.module = found.module;
    item.node = found.node;
    item.faceNode = *source.node;
    plan.items.push_back(item);
    return true;
}

CardBodyPlan CardBodyPlan::forFace(const CardLayout& layout, const FaceParamResolver& resolve, int bandKnobs) {
    CardBodyPlan plan;
    plan.face = true;
    CardLayout placed;
    placed.widthStep = layout.widthStep;
    for (const auto& source : layout.sections) {
        CardSection section = source;
        section.items.clear();
        section.visibleWhen.reset();
        for (const auto& item : source.items)
            if (const auto* p = std::get_if<CardParamItem>(&item); p != nullptr && addFaceItem(plan, *p, resolve))
                section.items.push_back(item);
        placed.sections.push_back(std::move(section));
    }
    placeFromLayout(nullptr, placed, plan);
    plan.more.clear();
    plan.evaluateConditions();
    applyMacroNames(plan);
    markFaceBand(plan, bandKnobs);
    return plan;
}

bool cardBodyIsSteppingKnob(const CardBodyItem& item) {
    const auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(item.param);
    return choice != nullptr && item.kind == CardBodyItem::Kind::KnobLarge &&
           synth::ui::NoteLengthSteps::of(choice->choices).has_value();
}

int cardBodyFeelRoom(const CardBodyPlan& plan, int group, int item) {
    const auto steps = [&plan](int i) { return i >= 0 && cardBodyIsSteppingKnob(plan.items[(size_t)i]); };
    bool any = steps(item);
    if (group >= 0)
        for (int member : plan.swapGroups[(size_t)group].members)
            any = any || steps(member);
    return any ? synth::ui::kNoteFeelPickerGap + synth::ui::kNoteFeelPickerHeight : 0;
}

juce::StringArray cardBodySegmentLabels(const juce::RangedAudioParameter& param) {
    if (const auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(&param))
        return choice->choices;
    if (isBool(param))
        return {param.getText(0.0f, 100), param.getText(1.0f, 100)};
    return {};
}

bool isContinuousKind(CardBodyItem::Kind kind) {
    using Kind = CardBodyItem::Kind;
    return kind == Kind::Knob || kind == Kind::KnobLarge || kind == Kind::FaderV || kind == Kind::FaderVLong ||
           kind == Kind::FaderH;
}

std::optional<CardBodyItem::Kind> cardBodyKindFor(const juce::RangedAudioParameter& param, CardWidget widget) {
    using Kind = CardBodyItem::Kind;
    const auto automatic = kindFor(param);
    const bool continuous = automatic == Kind::Knob;
    const auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(&param);
    const auto* integer = dynamic_cast<const juce::AudioParameterInt*>(&param);
    switch (widget) {
    case CardWidget::Knob:
        return continuous ? Kind::Knob : automatic;
    case CardWidget::KnobLarge:
        // A note-division choice is a stepping knob (NoteLengthKnob), the sibling of its free time's large knob.
        return continuous || (choice != nullptr && synth::ui::NoteLengthSteps::of(choice->choices).has_value())
                   ? Kind::KnobLarge
                   : automatic;
    case CardWidget::FaderV:
        return continuous ? Kind::FaderV : automatic;
    case CardWidget::FaderVLong:
        return continuous ? Kind::FaderVLong : automatic;
    case CardWidget::FaderH:
        return continuous ? Kind::FaderH : automatic;
    case CardWidget::XYPad:
        return continuous ? Kind::XYPad : automatic;
    case CardWidget::Button:
        return continuous && macroIndexOf(param.paramID) >= 0 ? Kind::Button : automatic;
    case CardWidget::Segmented:
        return (choice != nullptr || isBool(param)) && suitsSegmented(param) ? Kind::Segmented : automatic;
    case CardWidget::Stepper:
        return integer != nullptr ? Kind::Stepper : automatic;
    case CardWidget::Auto:
    case CardWidget::Toggle:
    case CardWidget::Choice:
    case CardWidget::Sync:
        return automatic;
    }
    return automatic;
}

juce::String CardBodyItem::captionText() const {
    if (caption.has_value())
        return *caption;
    return param != nullptr ? param->getName(100) : juce::String();
}

bool CardBodyItem::isLaneSync(const CardBodyPlan& plan) const {
    if (!sync || section < 0 || syncHosts.empty())
        return false;
    const auto& home = plan.sections[(size_t)section];
    return home.lane || home.flows();
}

juce::String CardBodyItem::key() const {
    return param != nullptr ? cardItemKey(faceNode, param->paramID) : juce::String();
}

int CardBodyPlan::findParam(const juce::String& paramId) const {
    if (isFaceItemKey(paramId))
        return findParam(cardItemKeyParam(paramId), cardItemKeyNode(paramId));
    for (int i = 0; i < (int)items.size(); ++i)
        if (items[(size_t)i].param != nullptr && items[(size_t)i].param->paramID == paramId)
            return i;
    return -1;
}

int CardBodyPlan::findParam(const juce::String& paramId, const juce::String& faceNode) const {
    for (int i = 0; i < (int)items.size(); ++i)
        if (items[(size_t)i].param != nullptr && items[(size_t)i].param->paramID == paramId &&
            items[(size_t)i].faceNode == faceNode)
            return i;
    return -1;
}

int xyPadHeight(const CardBodyItem& item) {
    const bool macro = (item.param != nullptr && macroIndexOf(item.param->paramID) >= 0) ||
                       (item.partner != nullptr && macroIndexOf(item.partner->paramID) >= 0);
    return macro ? cardbody::kXYPadStripsHeight : cardbody::kXYPadHeight;
}

// A Macros knob is captioned with its own name (Edit Layout's Name field), whatever label a layout gave it.
static void nameMacroItems(juce::AudioProcessor* fallback, CardBodyPlan& plan) {
    for (auto& item : plan.items) {
        auto* macros = dynamic_cast<MacroControlModule*>(item.module != nullptr ? item.module : fallback);
        const int index = macros != nullptr && item.param != nullptr ? macroIndexOf(item.param->paramID) : -1;
        if (index < 0)
            continue;
        const auto name = macros->getMacroName(index);
        if (item.kind == CardBodyItem::Kind::XYPad && item.partner != nullptr) {
            item.caption = name + " / " + macros->getMacroName(macroIndexOf(item.partner->paramID));
            continue;
        }
        item.caption = name == MacroControlModule::macroName(index) ? std::nullopt : std::optional(name);
    }
}

void applyMacroNames(juce::AudioProcessor& module, CardBodyPlan& plan) { nameMacroItems(&module, plan); }

void applyMacroNames(CardBodyPlan& plan) { nameMacroItems(nullptr, plan); }

bool cardBodyBuildsWidgetsFor(juce::AudioProcessor& module) {
    return dynamic_cast<MidiKeyboardModule*>(&module) == nullptr &&
           dynamic_cast<ExternalMidiModule*>(&module) == nullptr &&
           dynamic_cast<HostedPluginModule*>(&module) == nullptr;
}

// The bespoke cards lay their widgets out themselves, so a stored layout never moves anything on them;
// they always build from the automatic plan.
bool cardBodyLayoutIsDataDriven(juce::AudioProcessor& module) {
    if (!cardBodyBuildsWidgetsFor(module))
        return false;
    switch (typeOf(module)) {
    case ModuleType::Attenuverter:
    case ModuleType::ParametricEQ:
    case ModuleType::MacroInlet:
    case ModuleType::MacroOutlet:
    case ModuleType::MacroMidiInlet:
    case ModuleType::MacroMidiOutlet:
    case ModuleType::MacroSnapshots:
        return false;
    default:
        return true;
    }
}

} // namespace synth
