// ModuleComponentParkedEnd.cpp -- where a cable ends while its knob-only target is out of view, and the pickup of that
// end. A knob-only target has no jack to fall back on, so its cable ends on the control that brings the knob back, as
// a knob folded into the Oscillator's More row ends at the More button: the tab button of a knob on another tab, the
// tile of a Drum Kit pad that is not picked, the Snapshots button while the ring's knob is not on a panel; for the
// Sampler's Start and End (no jack either) the Sample segment of the Mode row, or Load Sample while there is no sample.
// A tab, pad or mode pick glides the ends (CableEndGlide). Every end on one tab, tile or control shares one dot: a
// click opens the list of what modulates the knobs there, a drag picks up the newest cable. docs/layout/cables.md.

#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/SamplerModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSection.h"
#include "UI/Graph/ModuleComponent/ParkedDotMetrics.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"

using namespace detail;

namespace {
constexpr float kParkedEndX = 10.0f;   // the fallback spot's x: where a gutter jack would be
constexpr float kParkedEndStep = 6.0f; // between two ends on the fallback spot, so their cables never meet
constexpr int kFallbackSlot = 0;       // the slot of every end that has no button of its own

static_assert(synth::ui::kParkedDotDiameter == ModuleComponent::kKnobLandingDotDiameter);

// How far the dot's centre sits in from a button's or tile's outer edge: the margin to the dot's near edge, then the
// dot's radius.
float parkedInsetFor() { return synth::ui::kParkedEdgeMargin + ModuleComponent::kKnobLandingDotDiameter * 0.5f; }

bool visibleUpTo(const juce::Component& card, const juce::Component& control) {
    const juce::Component* c = &control;
    for (; c != nullptr && c != &card; c = c->getParentComponent())
        if (!c->isVisible())
            return false;
    return c == &card;
}

// A slot per button: its place on the card, never 0 (the fallback's).
int slotFor(juce::Rectangle<int> button) { return 1 + button.getX() + button.getY() * 4096; }

// {that control, 0}, or the top of the wave's place when it is not on the card.
std::optional<std::pair<juce::Rectangle<int>, int>>
parkedHandlePlace(const juce::Component& card, synth::ui::SamplerChrome* chrome, const juce::Component* control) {
    if (chrome == nullptr)
        return std::nullopt;
    if (control != nullptr)
        return std::pair{card.getLocalArea(control, control->getLocalBounds()), 0};
    return std::pair{juce::Rectangle<int>(), chrome->getStartHandle().getTrack().getY()};
}
} // namespace

// {button or tile (card-local; empty: the fallback spot), fallback y} of a parked target. The tab button holding a knob
// on an unselected tab, else the tile of a pad not picked; else the strip's centre or the top of the pad panel, where
// the button is not on the card (a hidden pad).
std::optional<std::pair<juce::Rectangle<int>, int>>
ModuleComponent::parkedPlaceFor(const ModulationTarget& target) const {
    if (synth::ui::SnapshotsCard::isSnapTarget(target))
        return snapshotsCard_ != nullptr ? std::optional(std::pair{snapshotsCard_->button().getBounds(), 0})
                                         : std::nullopt;
    if (const auto* handle = dynamic_cast<const synth::ui::SampleRegionHandle*>(handleFor(target)))
        return handle->isOnWave()
                   ? std::nullopt
                   : parkedHandlePlace(*this, dynamic_cast<synth::ui::SamplerChrome*>(getInstrumentChrome()),
                                       parkedHandleControl());
    if (const auto* knob = tabbedKnobFor(target); knob != nullptr && !knob->isVisible())
        return parkedTabPlaceFor(*knob);
    if (!DrumKitModule::isPadParamId(target.paramId))
        return std::nullopt;
    for (const auto& entry : midiLearnableRegistry_->entries()) {
        if (entry.hosted || !DrumKitModule::isPadParamId(entry.paramId) || entry.component == nullptr)
            continue;
        const auto* panel = entry.component->getParentComponent();
        if (panel == nullptr || panel == this)
            continue;
        if (auto* chrome = dynamic_cast<synth::ui::DrumKitChrome*>(getInstrumentChrome())) {
            auto& grid = chrome->getPads().grid();
            const int pad = padIndexOf(target.paramId);
            if (visibleUpTo(*this, grid) && grid.isPadVisible(pad))
                return std::pair{getLocalArea(&grid, grid.padBounds(pad)), 0};
        }
        return std::pair{juce::Rectangle<int>(), getLocalArea(panel, panel->getLocalBounds()).getY()};
    }
    return std::nullopt;
}

// The button or tile `destChannel`'s parked end sits on (equal for ends sharing one); -1 when it is not parked.
int ModuleComponent::parkedCableSlot(int destChannel) const {
    if (dynamic_cast<ModuleBase*>(module) == nullptr)
        return -1;
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (target.channelIndex != destChannel)
            continue;
        if ((!target.knobOnly && handleFor(target) == nullptr) || getModTargetKnobAnchor(destChannel).has_value())
            return -1;
        const auto place = parkedPlaceFor(target);
        return !place.has_value() ? -1 : place->first.isEmpty() ? kFallbackSlot : slotFor(place->first);
    }
    return -1;
}

// Every end on one tab or tile is its one dot, at the right edge on the middle line; on the fallback spot, which has no
// dot to share, each rank sits one step lower, kept on the card.
std::optional<juce::Point<float>> ModuleComponent::parkedCableEnd(int destChannel, int rank) const {
    if (dynamic_cast<ModuleBase*>(module) == nullptr)
        return std::nullopt;
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (target.channelIndex != destChannel)
            continue;
        if ((!target.knobOnly && handleFor(target) == nullptr) || getModTargetKnobAnchor(destChannel).has_value())
            return std::nullopt;
        const auto place = parkedPlaceFor(target);
        if (!place.has_value())
            return std::nullopt;
        if (place->first.isEmpty()) {
            const float y = (float)place->second;
            const float step = (float)rank * kParkedEndStep;
            return juce::Point<float>{kParkedEndX,
                                      juce::jmin(y + step, juce::jmax(y, (float)getHeight() - kParkedEndStep))};
        }
        const auto& b = place->first;
        if (synth::ui::SnapshotsCard::isSnapTarget(target)) // its corner, clear of the glyph
            return snapshotsCard_->button().dotCentre() + b.getPosition().toFloat();
        return juce::Point<float>{(float)b.getRight() - parkedInsetFor(), (float)b.getCentreY()};
    }
    return std::nullopt;
}

// Where input jack `index` answers from while it belongs to a Sampler handle that is off the wave (it draws no jack).
std::optional<juce::Point<float>> ModuleComponent::offWaveHandleJack(int index) const {
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (mb == nullptr)
        return std::nullopt;
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh))
        if (mb->mapInputChannel(target.channelIndex).visibleJackIndex == index && handleFor(target) != nullptr)
            return parkedCableEnd(target.channelIndex, 0);
    return std::nullopt;
}

// The channel whose parked dot lies under card-local `local`, if any; where several cables share the dot, the one
// connected last (the newest attenuverter). The dot is 7 px across; the pickup reaches a few px past it, more on a
// zoomed-out canvas, as the knob's own does.
std::optional<int> ModuleComponent::parkedDotChannelAt(juce::Point<int> local) const {
    const float scale = hitToleranceScale();
    const float reach = kKnobLandingDotDiameter * 0.5f * scale + 4.0f * scale;
    const auto reachOf = [&](int target) { // the Snapshots button keeps the rest of its chip
        return snapshotsCard_ != nullptr && snapshotsCard_->isSnapChannel(target)
                   ? synth::ui::SnapshotsButton::kDotReach
                   : reach;
    };
    const auto origin = getPosition().toFloat();
    std::optional<int> channel;
    juce::uint32 newest = 0;
    for (const auto& cable : owner.buildVisibleCables())
        if (cable.parkedEnd && cable.destNodeId == nodeId.uid &&
            (cable.p2 - origin).getDistanceFrom(local.toFloat()) <= reachOf(cable.destChannel) &&
            (!channel.has_value() || cable.id.attenUid > newest)) {
            channel = cable.destChannel;
            newest = cable.id.attenUid;
        }
    return channel;
}

int ModuleComponent::snapshotsSlot() const {
    return snapshotsCard_ != nullptr ? slotFor(snapshotsCard_->button().getBounds()) : -1;
}

std::vector<int> ModuleComponent::parkedChannels(int slot) const {
    std::vector<int> channels;
    std::vector<ModulationTarget> fresh;
    if (slot <= kFallbackSlot || dynamic_cast<ModuleBase*>(module) == nullptr)
        return channels;
    for (const auto& target : modulationTargetsForPass(fresh))
        if (parkedCableSlot(target.channelIndex) == slot)
            channels.push_back(target.channelIndex);
    return channels;
}

// A knob-only target's jack index is past the visible jacks, which getPortCenter clamps: the wire would leave from an
// unrelated knob. It leaves from where that target's resting cable ends.
juce::Point<int> ModuleComponent::cableDragAnchor(int index, bool isInput) {
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (isInput && mb != nullptr && index >= mb->getVisibleInputPortCount()) {
        if (const auto parked = parkedCableEnd(index, 0))
            return parked->roundToInt();
        if (const auto knob = knobAnchorForVisibleInputJack(index))
            return knob->roundToInt();
        if (const auto* more = moreRowButtonForKnobOnlyJack(index))
            return {synth::ui::kJackInset, more->getBounds().getCentreY()};
    }
    return getPortCenter(index, isInput);
}

synth::ui::ModDotButton* ModuleComponent::getParkedDotButton(int slot) const {
    for (auto* button : parkedDotButtons_)
        if (button->getDestChannel() == slot) // a parked dot's button is keyed by its tab's or tile's slot
            return button;
    return nullptr;
}

void ModuleComponent::syncParkedDotButtons() {
    struct Dot {
        juce::Point<float> centre;
        int modulations = 0;
    };
    std::map<int, Dot> dots;
    // Only a tabbed card, a Drum Kit, a Sampler or a card with stored snapshots ever parks on a control: every other
    // card asks its module nothing.
    const bool canPark = dynamic_cast<DrumKitModule*>(module) != nullptr ||
                         dynamic_cast<SamplerModule*>(module) != nullptr || hasTabbedBody() ||
                         (snapshotsCard_ != nullptr && dynamic_cast<ModuleBase*>(module)->hasSnapshots());
    const JackLayoutPass pass; // one read of the targets for the whole sync
    if (canPark && owner.getModDot().cardHasKnobSources(nodeId)) {
        std::vector<ModulationTarget> fresh;
        for (const auto& target : modulationTargetsForPass(fresh)) {
            const int count = owner.getModDot().knobSourceCount(nodeId, target.channelIndex);
            const int slot = count > 0 ? parkedCableSlot(target.channelIndex) : -1;
            if (slot <= kFallbackSlot)
                continue;
            if (const auto end = parkedCableEnd(target.channelIndex, 0)) {
                dots[slot].centre = *end;
                dots[slot].modulations += count;
            }
        }
    }
    for (int i = parkedDotButtons_.size(); --i >= 0;)
        if (dots.count(parkedDotButtons_[i]->getDestChannel()) == 0)
            parkedDotButtons_.remove(i);
    for (const auto& [slot, dot] : dots) {
        auto* button = getParkedDotButton(slot);
        if (button == nullptr) {
            button = parkedDotButtons_.add(new synth::ui::ModDotButton(slot, *this));
            button->onActivate = [this, slot = slot] {
                if (auto* b = getParkedDotButton(slot))
                    owner.getModDot().toggleTabPanel(nodeId, slot, *b);
            };
            button->onStep = [this, slot = slot](float delta) {
                if (auto* b = getParkedDotButton(slot); b != nullptr && snapshotsCard_ != nullptr)
                    if (const int channel = snapshotsCard_->newestSnapChannel(); channel >= 0)
                        owner.getModDot().step(nodeId, channel, *b, delta);
            };
            addAndMakeVisible(button);
        }
        const auto name = parkedName(slot);
        const auto count = juce::String(dot.modulations) + (dot.modulations == 1 ? " modulation" : " modulations");
        const auto title = name + ", " + count;
        if (button->getTitle() != title) {
            button->setTitle(title);
            button->setTooltip(count + " under " + name + ". " +
                               (slot == snapshotsSlot() ? "Click to see them, drag to set the depth."
                                                        : "Click to see them, drag to connect another source."));
        }
        const auto centre = dot.centre.roundToInt();
        const auto bounds =
            juce::Rectangle<int>(synth::ui::ModDotButton::kSize, synth::ui::ModDotButton::kSize).withCentre(centre);
        if (button->getBounds() != bounds)
            button->setBounds(bounds);
        button->setDotOffset(dot.centre - centre.toFloat());
    }
}

bool ModuleComponent::pressParkedDot(const juce::MouseEvent& e) {
    parkedPress_.reset();
    const auto channel = parkedDotChannelAt(e.getPosition());
    if (!channel.has_value() || dynamic_cast<ModuleBase*>(module) == nullptr)
        return false;
    parkedPress_ = ParkedPress{parkedCableSlot(*channel), *channel, e.getScreenPosition(), false};
    // On the Snapshots button a drag sets the depth, as on a knob's dot; Cmd-drag picks the cable up.
    if (snapshotsCard_ != nullptr && snapshotsCard_->isSnapChannel(*channel) && !e.mods.isCommandDown()) {
        parkedPress_->depth = true;
        owner.getModDot().routeGesture(nodeId, *channel, snapshotsCard_->button(),
                                       getParkedDotButton(parkedPress_->slot), e, 0);
    }
    return true;
}

// Past the click threshold the cable comes off, by its input jack, as the dot on a knob does.
void ModuleComponent::dragParkedDot(const juce::MouseEvent& e) {
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (parkedPress_.has_value() && parkedPress_->depth) {
        owner.getModDot().dragged(e);
        return;
    }
    if (!parkedPress_.has_value() || parkedPress_->dragging || mb == nullptr ||
        e.getScreenPosition().getDistanceFrom(parkedPress_->downAt) < synth::ui::ModDotController::kClickThresholdPx)
        return;
    parkedPress_->dragging = true;
    owner.getModDot().closePopover(); // the list is of what was there before the cable moved
    owner.beginConnectionDrag(this, mb->mapInputChannel(parkedPress_->channel).visibleJackIndex, /*isInput*/ true,
                              /*isMidi*/ false, e.getScreenPosition());
}

// True when the release was a click on a dot (it opens or closes the panel); a drag ends as any cable drag does.
bool ModuleComponent::releaseParkedDot(const juce::MouseEvent& e) {
    const auto press = std::exchange(parkedPress_, std::nullopt);
    if (!press.has_value() || press->dragging)
        return false;
    if (press->depth) {
        auto& dot = owner.getModDot();
        const bool click = !dot.hasCrossedThreshold() && e.getNumberOfClicks() < 2;
        if (click)
            dot.cancel(); // its own click lists one input's sources; the button's dot stands for all of them
        dot.released(e);
        if (!click)
            return true;
    }
    if (auto* button = getParkedDotButton(press->slot))
        owner.getModDot().toggleTabPanel(nodeId, press->slot, *button);
    return true;
}
