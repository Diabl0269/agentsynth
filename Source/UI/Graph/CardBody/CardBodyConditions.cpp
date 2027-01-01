// CardBodyConditions.cpp -- a card body's conditions, read live: an item's `when` (show: present only
// while it holds; dim: greyed out unless it holds), a section's `visibleWhen`, and the code dim rules of
// a code default. Choice conditions match value strings, bool ones "true"/"false".
// docs/layout/module-card-layout.md#rendering.
#include "CardBody.h"
#include "CardBodyMoreButton.h"
#include "CardBodyPlan.h"
#include "CardBodySwapMotion.h"
#include "CardHeightGlide.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/ParameterText.h"
#include "Modules/Snapshots/RestingValue.h"
#include "PolarityChip.h"
#include "PolarityMarks.h"
#include "PolarityMenuItem.h"
#include "UI/Graph/CardBody/CardBodyHost.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/CardWidgets/CardButton.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BipolarMark.h"
#include <algorithm>
#include <set>

namespace synth {

bool cardConditionHolds(const CardCondition& condition, juce::AudioProcessor& module) {
    auto* param = findParameterByID(&module, condition.param);
    if (param == nullptr)
        return true;
    const float value = restingValueOf(*param); // a modulated snapshot ring must not relayout the card
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(param))
        return condition.is.contains(choice->choices[juce::roundToInt(choice->convertFrom0to1(value))]);
    if (dynamic_cast<juce::AudioParameterBool*>(param) != nullptr)
        return condition.is.contains(value >= 0.5f ? "true" : "false");
    return true;
}

namespace {

bool assign(bool& target, bool value) {
    const bool changed = target != value;
    target = value;
    return changed;
}

constexpr const char* kDimmedHint = "Inactive in this mode";
constexpr const char* kDimmedTooltipSuffix = " (inactive in this mode)";

void markDimmed(juce::Component& component, bool dimmed) {
    if ((bool)component.getProperties()[synth::theme::AppLookAndFeel::kDimmedProperty] == dimmed)
        return;
    component.getProperties().set(synth::theme::AppLookAndFeel::kDimmedProperty, dimmed);
    component.repaint();
}

// A screen reader hears the hint as the control's description, and the tooltip carries it too; both go
// again when the dim lifts. Only the suffix this adds is ever removed, so a tooltip the MIDI Learn
// badge composes keeps the rest of its text.
void describeDimmed(juce::Component& widget, bool dimmed) {
    if (dimmed)
        widget.setDescription(kDimmedHint);
    else if (widget.getDescription() == kDimmedHint)
        widget.setDescription({});
    auto* tip = dynamic_cast<juce::SettableTooltipClient*>(&widget);
    if (tip == nullptr)
        return;
    const auto tooltip = tip->getTooltip();
    const bool hinted = tooltip.endsWith(kDimmedTooltipSuffix);
    if (dimmed && !hinted)
        tip->setTooltip(tooltip + kDimmedTooltipSuffix);
    else if (!dimmed && hinted)
        tip->setTooltip(tooltip.dropLastCharacters((int)juce::String(kDimmedTooltipSuffix).length()));
}

// A disabled control's tooltip and description are the hint; the tooltip it had comes back with the control.
constexpr const char* kPreBlockTooltip = "preBlockTooltip";
constexpr const char* kPreBlockDescription = "preBlockDescription";

void describeDisabled(juce::Component& widget, const juce::String& hint) {
    auto& props = widget.getProperties();
    auto* tip = dynamic_cast<juce::SettableTooltipClient*>(&widget);
    const bool blocked = props.contains(kPreBlockTooltip);
    if (hint.isNotEmpty() && !blocked) {
        props.set(kPreBlockTooltip, tip != nullptr ? tip->getTooltip() : juce::String());
        props.set(kPreBlockDescription, widget.getDescription());
    }
    if (hint.isNotEmpty()) {
        widget.setDescription(hint);
        if (tip != nullptr)
            tip->setTooltip(hint);
    } else if (blocked) {
        widget.setDescription(props[kPreBlockDescription].toString());
        if (tip != nullptr)
            tip->setTooltip(props[kPreBlockTooltip].toString());
        props.remove(kPreBlockTooltip);
        props.remove(kPreBlockDescription);
    }
}

// The processor an item's conditions and rules read: its own, else the body's.
juce::AudioProcessor* processorOf(const CardBodyItem& item, juce::AudioProcessor* fallback) {
    return item.module != nullptr ? item.module : fallback;
}

bool ruleApplies(const CardBodyPlan& plan, int item, bool hides, juce::AudioProcessor* fallback) {
    auto* module = processorOf(plan.items[(size_t)item], fallback);
    if (module == nullptr)
        return false;
    for (const auto& rule : plan.dimRules)
        if (rule.item == item && rule.hides == hides && rule.dims(*module))
            return true;
    return false;
}

} // namespace

juce::String CardBodyPlan::disabledHint(int item, juce::AudioProcessor* module) const {
    module = item >= 0 && item < (int)items.size() ? processorOf(items[(size_t)item], module) : module;
    if (module == nullptr)
        return {};
    for (const auto& rule : dimRules)
        if (rule.item == item && rule.disabledHint.isNotEmpty() && rule.dims(*module))
            return rule.disabledHint;
    return {};
}

CardBodyPlan::ConditionChange CardBodyPlan::evaluateConditions(juce::AudioProcessor* module) {
    ConditionChange change;
    for (auto& section : sections) {
        const bool visible =
            !section.visibleWhen.has_value() || module == nullptr || cardConditionHolds(*section.visibleWhen, *module);
        change.sections |= assign(section.visible, visible);
    }
    for (int i = 0; i < (int)items.size(); ++i) {
        auto& item = items[(size_t)i];
        auto* own = processorOf(item, module);
        const bool holds = !item.when.has_value() || own == nullptr || cardConditionHolds(*item.when, *own);
        const bool show = item.when.has_value() && item.when->effect == CardConditionEffect::Show;
        change.any |= assign(item.shown, (!show || holds) && !ruleApplies(*this, i, true, module));
        change.any |= assign(item.dimmed, (!show && !holds) || ruleApplies(*this, i, false, module));
    }
    change.any |= change.sections;
    return change;
}

std::vector<juce::RangedAudioParameter*> CardBodyPlan::watchedParameters(juce::AudioProcessor* module) const {
    std::vector<juce::RangedAudioParameter*> watched;
    std::set<juce::RangedAudioParameter*> seen;
    auto add = [&](juce::RangedAudioParameter* param) {
        if (param != nullptr && seen.insert(param).second)
            watched.push_back(param);
    };
    auto addId = [&](juce::AudioProcessor* owner, const juce::String& id) {
        if (owner != nullptr)
            add(findParameterByID(owner, id));
    };
    for (const auto& section : sections)
        if (section.visibleWhen.has_value())
            addId(module, section.visibleWhen->param);
    for (const auto& item : items)
        if (item.when.has_value())
            addId(processorOf(item, module), item.when->param);
    for (const auto& rule : dimRules)
        for (auto* param : rule.watched)
            add(param);
    return watched;
}

bool CardBodyPlan::isOnCard(int item) const {
    if (item < 0 || item >= (int)items.size())
        return false;
    const auto onCard = [this](int section) {
        if (section < 0 || !(sections[(size_t)section].visible || sections[(size_t)section].holding))
            return false; // a section fading out is still on the card
        const int group = sections[(size_t)section].tabGroup;
        return group < 0 || tabGroups[(size_t)group].sections[(size_t)tabGroups[(size_t)group].selected] == section;
    };
    const auto& planned = items[(size_t)item];
    return onCard(planned.section) ||
           std::any_of(planned.alsoIn.begin(), planned.alsoIn.end(), [&](const auto& p) { return onCard(p.section); });
}

bool CardBodyPlan::isInAltGroup(int item) const {
    if (item < 0 || item >= (int)items.size())
        return false;
    const auto& planned = items[(size_t)item];
    const auto inGroup = [this](int section) { return section >= 0 && sections[(size_t)section].altGroup >= 0; };
    return inGroup(planned.section) ||
           std::any_of(planned.alsoIn.begin(), planned.alsoIn.end(), [&](const auto& p) { return inGroup(p.section); });
}

std::optional<juce::Point<int>> CardBodyPlan::atIn(int item, int section) const {
    const auto& planned = items[(size_t)item];
    if (planned.section == section)
        return planned.at;
    for (const auto& placement : planned.alsoIn)
        if (placement.section == section)
            return placement.at;
    return std::nullopt;
}

std::optional<juce::Point<int>> CardBodyPlan::nudgeIn(int item, int section) const {
    const auto& planned = items[(size_t)item];
    if (planned.section == section)
        return planned.nudge;
    for (const auto& placement : planned.alsoIn)
        if (placement.section == section)
            return placement.nudge;
    return std::nullopt;
}

bool CardBodyPlan::isTabbed(int item) const {
    if (item < 0 || item >= (int)items.size())
        return false;
    const int section = items[(size_t)item].section;
    return section >= 0 && sections[(size_t)section].tabGroup >= 0;
}

juce::String CardBodyPlan::tabTitle(int section) const {
    const auto& title = sections[(size_t)section].title;
    return title.has_value() && title->trim().isNotEmpty() ? title->trim() : sections[(size_t)section].id;
}

bool CardBodyPlan::hasFooter() const {
    for (const auto& section : sections)
        if (section.footer)
            return true;
    return false;
}

bool CardBodyPlan::hasLanes() const {
    for (const auto& section : sections)
        if (section.lane)
            return true;
    return false;
}

bool CardBodyPlan::hasModeRow() const {
    for (const auto& section : sections)
        if (section.mode)
            return true;
    return false;
}

bool CardBodyPlan::isModeSelector(int item) const {
    const auto& planned = items[(size_t)item];
    if (planned.section < 0 || !sections[(size_t)planned.section].mode)
        return false;
    const auto& list = sections[(size_t)planned.section].items;
    return !list.empty() && list.front() == item &&
           (planned.widgetAsked == CardWidget::Segmented || planned.widgetAsked == CardWidget::Choice);
}

// ---- The live card body ----------------------------------------------------------------------------

// What shows now: a More-row parameter while the row is unfolded; a placed one while its section is
// shown (a tab section only while its tab is selected) and (in a swap group) its condition holds. Only
// those the body governs are touched (the More row, swap groups, conditional and tab sections), so a
// widget a card hides itself stays as the card left it. A folded, swapped-out or other-tab widget is hidden, not
// destroyed: it keeps its attachment, MIDI Learn entry and value. A dimmed widget and its caption are
// marked (AppLookAndFeel::kDimmedProperty), which the look-and-feel paints greyed out; it keeps its
// cell and stays enabled, so it is still a Tab stop, in the accessibility tree and operable.
void CardBody::applyVisibility() {
    const std::set<int> inMore(plan_.more.begin(), plan_.more.end());
    std::set<int> dimmable, ruleHidden;
    for (const auto& rule : plan_.dimRules) {
        dimmable.insert(rule.item);
        if (rule.hides)
            ruleHidden.insert(rule.item);
    }
    for (int i = 0; i < (int)plan_.items.size(); ++i) {
        auto& item = plan_.items[(size_t)i];
        const bool folded = inMore.count(i) > 0;
        const bool governed = folded || item.swapGroup >= 0 || plan_.isTabbed(i) || ruleHidden.count(i) > 0 ||
                              (item.section >= 0 && plan_.sections[(size_t)item.section].visibleWhen.has_value());
        bool visible = folded ? moreUnfolded_ && item.shown : plan_.isOnCard(i) && item.shown;
        if (item.kind == CardBodyItem::Kind::View)
            visible = visible && item.open; // a view the card's toggle closed stays closed
        const bool dims = item.when.has_value() || dimmable.count(i) > 0;
        const auto disabledHint = plan_.disabledHint(i, module_);
        const bool disablable = std::any_of(plan_.dimRules.begin(), plan_.dimRules.end(), [i](const auto& rule) {
            return rule.item == i && rule.disabledHint.isNotEmpty();
        });
        // A fade owns its controls while it runs (More row, a conditional section).
        // (a More control a rule has taken out is not the row's fade's to hide)
        const bool faded = (folded && item.shown && fadeOwnsMore()) || fadeOwnsSection(item.section);
        for (auto* component : {item.widget, item.label}) {
            if (component == nullptr)
                continue;
            if (governed && !faded)
                component->setVisible(visible && !isHeldBySwap(*component)); // an arriving control waits its turn
            if (dims)
                markDimmed(*component, item.dimmed);
        }
        if (disablable && item.widget != nullptr)
            item.widget->setEnabled(disabledHint.isEmpty());
        if (dims && item.widget != nullptr && dimHintsReady_) {
            if (disabledHint.isNotEmpty()) {
                describeDimmed(*item.widget, false);
                describeDisabled(*item.widget, disabledHint);
            } else {
                describeDisabled(*item.widget, {});
                describeDimmed(*item.widget, item.dimmed);
            }
        }
    }
    for (int s = 0; s < (int)plan_.sections.size(); ++s)
        if (const auto& section = plan_.sections[(size_t)s]; section.header != nullptr && !fadeOwnsSection(s))
            section.header->setVisible(section.visible);
    for (int s = 0; s < (int)plan_.sections.size(); ++s)
        if (const auto& section = plan_.sections[(size_t)s]; section.divider != nullptr && !fadeOwnsSection(s))
            section.divider->setVisible(section.visible);
    if (moreButton_ != nullptr) {
        moreButton_->setUnfolded(moreUnfolded_);
        moreButton_->setHiddenCount(shownMoreCount());
    }
}

void CardBody::applyDimHints() {
    dimHintsReady_ = true;
    applyVisibility();
}

// A swap group whose members are all hidden (a lone `show` control off in this mode, the Filter's Morph knobs in LP24)
// takes no cell, so its jack goes to the gutter like any hidden knob's; only a member beside a shown one keeps the
// cell.
bool CardBody::isSwappedOut(const juce::Component& widget) const {
    const auto groupShows = [this](int group) {
        for (int member : plan_.swapGroups[(size_t)group].members)
            if (plan_.items[(size_t)member].shown)
                return true;
        return false;
    };
    for (int i = 0; i < (int)plan_.items.size(); ++i) {
        const auto& item = plan_.items[(size_t)i];
        if (item.widget == &widget)
            // An arriving control the swap motion still holds hidden keeps its cell (and its CV jack on it) too:
            // its jack must not drop to the gutter, over the graph, for the length of the shrink.
            return (item.swapGroup >= 0 && !item.shown && groupShows(item.swapGroup) && plan_.isOnCard(i)) ||
                   (plan_.isInAltGroup(i) && !plan_.isOnCard(i)) || (plan_.isOnCard(i) && isHeldBySwap(widget));
    }
    return false;
}

// Only the parameters a condition reads are listened to. Their callbacks can arrive on the audio
// thread, so they only queue a re-read on the message thread.
void CardBody::startWatchingConditions() {
    watched_ = plan_.watchedParameters(module_);
    for (auto* param : watched_)
        param->addListener(this);
}

// During an undo the processor may already be freed: then its parameters are not touched at all.
void CardBody::stopWatchingConditions(bool processorAlive) {
    cancelPendingUpdate();
    if (processorAlive)
        for (auto* param : watched_)
            param->removeListener(this);
    watched_.clear();
}

void CardBody::parameterValueChanged(int, float) { triggerAsyncUpdate(); }

void CardBody::parameterGestureChanged(int, bool) {}

void CardBody::handleAsyncUpdate() { refreshConditions(); }

// A renamed Macros knob: the caption and the screen-reader title follow the module's name for it.
void CardBody::refreshMacroNames() {
    applyMacroNames(plan_);
    for (auto& item : plan_.items) {
        if (item.param == nullptr || macroIndexOf(item.param->paramID) < 0)
            continue;
        if (auto* label = dynamic_cast<juce::Label*>(item.label))
            label->setText(item.captionText(), juce::dontSendNotification);
        if (item.kind == CardBodyItem::Kind::XYPad)
            refreshXYPad(item);
        else if (auto* button = dynamic_cast<synth::ui::CardButton*>(item.widget))
            button->setDisplayName(item.captionText());
        else if (item.widget != nullptr)
            item.widget->setTitle(macroWidgetTitle(item));
    }
    refreshPolarityChips();
}

bool CardBody::pollMacros() {
    const auto* macros = dynamic_cast<const MacroControlModule*>(module_);
    if (macros == nullptr)
        return false;
    bool changed = false;
    for (auto& item : plan_.items)
        if (item.kind == CardBodyItem::Kind::XYPad)
            refreshXYPad(item); // an axis flipping Uni/Bi changes its reading
    if (macros->getNamesRevision() != macroNamesSeen_) {
        macroNamesSeen_ = macros->getNamesRevision();
        refreshMacroNames();
        changed = true;
    }
    return changed;
}

// A swap or a dim keeps the card's size; a section or a column appearing or going changes it, and then the card
// goes through the same resize path as any other growth (make room, and give it back on a shrink).
// A swap in place moves nothing else: the leaving controls are pictured before the card changes and shrink away,
// then the arriving ones grow (CardBodySwapMotion.cpp); a card that changed height lands at once, unless it glides
// (the Macros count): then the knobs ride the glide, starting on its first frame and landing on its last. A change
// during a running swap adds a wave to it instead of landing it.
void CardBody::refreshConditions() {
    for (auto& entry : polarity_) // a snapshot flips the switch without telling its listeners
        entry.marks->refreshNow();
    if (watched_.empty())
        return;
    const bool animate = canAnimateSwap();
    // A change that comes while a swap runs adds to it (what is growing keeps growing, a held arrow reads as one
    // motion); one that cannot (a mixed swap still shrinking, no animation) lands it first.
    if (!animate || swap_ == nullptr || !swap_->canRetarget())
        finishSwapMotion();
    auto snapshot = animate ? snapshotForSwap() : SwapSnapshot();
    std::vector<bool> sectionWasVisible;
    for (const auto& section : plan_.sections)
        sectionWasVisible.push_back(section.visible);
    if (!plan_.evaluateConditions(module_).any)
        return;
    // A plain section that comes or goes fades (it is no swap): one going stays laid out until it has faded out, then
    // the card closes up; one coming is laid out at once and fades in. Everything else swaps or lands as before.
    beginSectionFades(sectionWasVisible);
    if (moreFade_.isAttached() && shownMoreCount() != moreFadeCount_) {
        // A rule changed what the row holds while it was opening or folding: land that first.
        if (moreFade_.isFading()) {
            moreFade_.get()->snapTo(moreUnfolded_);
            host_->updateLayout();
            finishMoreResize();
        }
        attachMoreFade();
    }
    // When nothing but fading-out sections flipped, the card stays exactly as it is until they have gone.
    bool onlyLeaving = !startingSections_.empty();
    for (int s = 0; s < (int)plan_.sections.size(); ++s)
        if (plan_.sections[(size_t)s].visible != sectionWasVisible[(size_t)s] &&
            (!startingSections_.count(s) || plan_.sections[(size_t)s].visible))
            onlyLeaving = false;
    if (animate)
        pictureLeavingControls(snapshot);
    applyVisibility();
    // The fades start before the layout: a section coming is already shown (at alpha 0) when the card measures, so the
    // jacks of its knobs leave the gutter as they will stay.
    for (int s : std::exchange(startingSections_, {}))
        sectionFades_[(size_t)s].get()->setShown(plan_.sections[(size_t)s].visible);
    const int height = host_->hostComponent().getHeight();
    const int width = host_->hostComponent().getWidth(); // a lane that gains or loses a column
    // A Macros bank's new height glides and makes room itself; its knobs then swap like any control (below).
    const bool glided = !onlyLeaving && host_->updateLayoutGliding();
    const bool resized =
        !glided && (host_->hostComponent().getHeight() != height || host_->hostComponent().getWidth() != width);
    if (resized) {
        finishSwapMotion(); // a card that changes size whole lands what was moving
        host_->moduleResized();
    }
    host_->hostComponent().repaint();
    if (animate && !resized)
        startSwapMotion(snapshot, glided ? CardHeightGlide::durationMs() : 0.0);
    if (onConditionsApplied)
        onConditionsApplied();
}

// ---- The bipolar mark (docs/layout/polarity-mark.md): a Macros controller set to Bi shows a centre tick on its knob,
// a centre fill and notches on its fader, a zero line on its XY pad axis and a signed value, and says "bipolar" in its
// name. The jack's mark is the card's own paint (PolarityJackMark.cpp).
// Only a module with a switchable output gets marks: the card's own, or on a face (which has none of its own) every
// member whose controls it draws. The first push is the module's state as it is, so a card built for a loaded project
// (or rebuilt for a new layout preset) shows its marks at once.
void CardBody::startPolarityMarks() {
    std::vector<juce::AudioProcessor*> modules;
    if (module_ != nullptr)
        modules.push_back(module_);
    else
        for (const auto& item : plan_.items)
            if (item.module != nullptr && std::find(modules.begin(), modules.end(), item.module) == modules.end())
                modules.push_back(item.module);
    for (auto* module : modules) {
        auto marks = std::make_unique<PolarityMarks>(host_->hostComponent(), *module);
        if (!marks->any())
            continue;
        marks->onMarksChanged = [this] {
            applyPolarityMarks();
            host_->hostComponent().repaint(); // the jack's mark
        };
        marks->onPolarityChanged = [this] {
            refreshPolarityText();
            host_->syncPortAccessibility(); // the jack's name says its range
        };
        polarity_.push_back({module, std::move(marks)});
    }
    if (polarity_.empty())
        return;
    applyPolarityMarks();
    refreshPolarityText();
}

PolarityMarks* CardBody::marksOf(const juce::AudioProcessor* module) const noexcept {
    for (const auto& entry : polarity_)
        if (entry.module == module)
            return entry.marks.get();
    return nullptr;
}

void CardBody::stepPolarityMarksForTest(double ms) {
    for (auto& entry : polarity_)
        entry.marks->stepForTest(ms);
}

void CardBody::releasePolarityMarks(const std::function<bool(const juce::AudioProcessor*)>& alive) {
    for (auto& entry : polarity_)
        entry.marks->release(alive(entry.module));
}

// One chip per controller on its own control, in every view. Its click is the right-click item's write (one undo step),
// refused while a project is still revealing; the chip then follows the parameter like the marks do.
void CardBody::addPolarityChip(juce::Component& control, int macroIndex, juce::AudioProcessorGraph::NodeID node,
                               bool secondAxis) {
    using Place = PolarityChip::Place;
    const auto* fader = dynamic_cast<synth::ui::CardFader*>(&control);
    const bool vertical = fader != nullptr && fader->isVerticalFader();
    const auto place = dynamic_cast<synth::ui::CardXYPad*>(&control) != nullptr
                           ? (secondAxis ? Place::padY : Place::padX)
                       : vertical ? Place::fader
                                  : Place::knob;
    if (vertical)
        static_cast<synth::ui::CardFader&>(control).reserveBelowValueText(PolarityChip::kFaderBand);
    if (auto* pad = dynamic_cast<synth::ui::CardXYPad*>(&control))
        pad->showAxisStrips();
    auto* chip = new PolarityChip(control, macroIndex, place,
                                  [host = host_.get(),
                                   card = juce::Component::SafePointer<juce::Component>(&host_->hostComponent()),
                                   macroIndex, node] {
                                      if (card != nullptr && !host->refusesEdit())
                                          host->toggleMacroPolarity(node.uid != 0 ? node : host->ownNode(), macroIndex);
                                  });
    widgets_.add(
        chip); // after its control, so it goes first: a chip left behind would keep calling a host that is gone
    host_->listenToMouse(*chip, node, false); // a right press on it opens its control's menu
}

void CardBody::refreshPolarityChips() {
    for (auto& item : plan_.items) {
        const auto* macros = dynamic_cast<const MacroControlModule*>(item.module);
        if (macros == nullptr || item.param == nullptr || item.widget == nullptr)
            continue;
        std::vector<const juce::RangedAudioParameter*> params{item.param};
        if (item.kind == CardBodyItem::Kind::XYPad && item.partner != nullptr)
            params.push_back(item.partner);
        for (const auto* param : params)
            if (const int index = macroIndexOf(param->paramID); index >= 0)
                if (auto* chip = PolarityChip::of(*item.widget, index))
                    chip->follow(macros->isBipolar(index), macros->getMacroName(index));
    }
}

void CardBody::applyPolarityMarks() {
    for (auto& item : plan_.items) {
        const int index = item.param != nullptr ? macroIndexOf(item.param->paramID) : -1;
        const auto* marks = marksOf(item.module);
        if (index < 0 || item.widget == nullptr || marks == nullptr)
            continue;
        if (auto* pad = dynamic_cast<synth::ui::CardXYPad*>(item.widget)) {
            const int y = item.partner != nullptr ? macroIndexOf(item.partner->paramID) : -1;
            pad->setBipolarMarks(marks->mark(index), y >= 0 ? marks->mark(y) : 0.0f);
        } else if (dynamic_cast<juce::Slider*>(item.widget) != nullptr) {
            synth::theme::setBipolarMark(*item.widget, marks->mark(index));
        }
    }
}

// The words follow the switch at once (the mark is what fades): the value reads signed, the name says "bipolar".
void CardBody::refreshPolarityText() {
    refreshPolarityChips();
    for (auto& item : plan_.items) {
        if (item.param == nullptr || macroIndexOf(item.param->paramID) < 0 || item.widget == nullptr)
            continue;
        if (item.kind == CardBodyItem::Kind::XYPad) {
            refreshXYPad(item);
        } else if (auto* slider = dynamic_cast<juce::Slider*>(item.widget)) {
            slider->setTitle(macroWidgetTitle(item));
            slider->updateText();
        }
    }
}

juce::String CardBody::macroWidgetTitle(const CardBodyItem& item) const {
    const auto* macros = dynamic_cast<const MacroControlModule*>(item.module);
    const int index = item.param != nullptr ? macroIndexOf(item.param->paramID) : -1;
    const bool bipolar = macros != nullptr && index >= 0 && macros->isBipolar(index);
    return item.captionText() + (bipolar ? ", bipolar" : "");
}

// A bipolar controller's value reads -100..100 % around its centre (what its output sends, -1..1), and typed text
// is read the same way. The parameter's own text cannot do this (its range is 0..1, so "-30" clamps to 0), so the
// slider's text functions are wrapped after the attachment set them; the magnitude goes through the slider's own
// formatter, so a fader keeps its compact text rules.
void CardBody::showBipolarValues(juce::Slider& slider, const CardBodyItem& item, int macroIndex) {
    const auto* macros = dynamic_cast<const MacroControlModule*>(item.module);
    if (macros == nullptr)
        return;
    auto toText = slider.textFromValueFunction;
    auto fromText = slider.valueFromTextFunction;
    const auto alive = widgetsAlive_;
    slider.textFromValueFunction = [toText, macros, macroIndex, alive](double value) {
        if (!*alive || !macros->isBipolar(macroIndex))
            return toText ? toText(value) : juce::String(value);
        const double signedValue = value * 2.0 - 1.0;
        const auto magnitude = std::abs(signedValue);
        const auto text = toText ? toText(magnitude) : juce::String(magnitude);
        const bool showsZero = juce::roundToInt(magnitude * 100.0) == 0;
        return signedValue < 0.0 && !showsZero ? "-" + text : text;
    };
    slider.valueFromTextFunction = [fromText, macros, macroIndex, alive](const juce::String& text) {
        if (!*alive || !macros->isBipolar(macroIndex))
            return fromText ? fromText(text) : text.getDoubleValue();
        return (double)juce::jlimit(0.0f, 1.0f, (synth::fractionFromText(text) + 1.0f) * 0.5f);
    };
}

} // namespace synth
