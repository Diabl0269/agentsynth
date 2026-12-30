// ModuleComponentKeyboard.cpp
//
// Stepping into a card from the keyboard (docs/layout/selection.md#keyboard). Return on the canvas
// (CanvasCardKeyboard) calls enterFromKeyboard(); from then on the card's controls hold focus,
// Tab/Shift+Tab walk them, and Escape -- or Tab past the last control / Shift+Tab before the
// first -- hands focus back to the canvas with the card still selected, so focus is never trapped
// inside a card. The knobs turn themselves (CardKnobSlider::keyPressed); a key a control leaves
// alone bubbles up to keyPressed() here before it can reach the canvas.

#include "ModuleComponent.h"
#include "ModuleComponentEQCompare.h"
#include "Modules/CardLayout.h"
#include "UI/Graph/CardBody/CardBodyQueries.h"
#include "UI/Graph/CardWidgets/NoteLengthFader.h"
#include "UI/Graph/CardWidgets/NoteLengthKnob.h"
#include "UI/Graph/DrumSequencerLink.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/ModuleViews/DrumSequencer/DrumSequencerCardView.h"
#include "UI/ModuleViews/EQBandChip.h"
#include <algorithm>
#include <tuple>

namespace {

bool isKeyboardStop(const juce::Component& c) {
    return dynamic_cast<const juce::Slider*>(&c) != nullptr || dynamic_cast<const juce::ComboBox*>(&c) != nullptr ||
           dynamic_cast<const juce::Button*>(&c) != nullptr || c.getWantsKeyboardFocus();
}

// A stock control is one stop: its own parts (a slider's value box, a combo's label) are not. The note-division
// fader's S | T | D picker is a control of its own inside it, so it is a stop too, and so are the open EQ band chip's
// power and headphones buttons.
void collectStops(juce::Component& parent, std::vector<juce::Component*>& out) {
    for (auto* child : parent.getChildren()) {
        if (!child->isVisible() || !child->isEnabled() || child->getBounds().isEmpty())
            continue;
        if (auto* lengths = dynamic_cast<synth::ui::NoteLengthFader*>(child)) {
            out.push_back(lengths);
            out.push_back(&lengths->getPicker());
        } else if (auto* chip = dynamic_cast<synth::ui::EQBandChip*>(child)) {
            out.push_back(chip);
            collectStops(*chip, out);
        } else if (auto* drums = dynamic_cast<synth::ui::DrumSequencerCardView*>(child)) {
            const auto stops = drums->keyboardStops();
            out.insert(out.end(), stops.begin(), stops.end());
        } else if (isKeyboardStop(*child))
            out.push_back(child);
        else
            collectStops(*child, out);
    }
}

} // namespace

// Body controls first, top to bottom then left to right, so Return lands on the first knob, toggle
// or combo rather than on Bypass; the header buttons (Bypass, Mute, Delete, ...) close the cycle.
std::vector<juce::Component*> ModuleComponent::getKeyboardControls() {
    std::vector<juce::Component*> stops;
    collectStops(*this, stops);
    // The step grid is a stop that holds more of them: its tools, page strip and lane chips.
    if (auto* steps = cardBody_ != nullptr ? synth::cardBodyViewOf(*cardBody_, synth::CardView::StepGrid) : nullptr;
        std::find(stops.begin(), stops.end(), steps) != stops.end())
        collectStops(*steps, stops);
    if (titleEditor != nullptr)
        stops.erase(std::remove(stops.begin(), stops.end(), titleEditor.get()), stops.end());

    auto* const drums = synth::ui::drumSequencerViewOf(*this);
    const auto drumStops = drums != nullptr ? drums->keyboardStops() : std::vector<juce::Component*>();

    // A mod dot sorts as its knob, just after it, so Tab visits the dot right after the control it modulates.
    auto key = [this, drums, &drumStops](juce::Component* c) {
        int afterOwner = 0;
        if (auto* dot = dynamic_cast<synth::ui::ModDotButton*>(c); dot != nullptr && dot->getKnob() != nullptr) {
            c = dot->getKnob();
            afterOwner = 1;
        }
        // A note-division picker sorts as its fader, just after it.
        if (auto* lengths = dynamic_cast<synth::ui::NoteLengthFader*>(c->getParentComponent())) {
            c = lengths;
            afterOwner = 1;
        }
        // A length knob's picker is the knob's neighbour, not its child: it sorts as the knob, just after it.
        if (auto* picker = dynamic_cast<synth::ui::NoteLengthKnob::Picker*>(c)) {
            c = &picker->owner;
            afterOwner = 1;
        }
        // The open chip's power and headphones buttons sort as their chip, power then headphones.
        if (auto* chip = dynamic_cast<synth::ui::EQBandChip*>(c->getParentComponent())) {
            afterOwner = c->getX() < chip->getWidth() / 2 ? 1 : 2;
            c = chip;
        }
        // The Sampler's Start and End sit on the wave, above the Load row, and move: Tab reads them after that row,
        // Start then End, wherever they are.
        if (auto* handle = dynamic_cast<synth::ui::SampleRegionHandle*>(c);
            handle != nullptr && handle->getTabAfter() != nullptr) {
            afterOwner += handle->getEdge() == synth::ui::SampleRegionHandle::Edge::Start ? 1 : 3;
            c = handle->getTabAfter();
        }
        const auto area = getLocalArea(c->getParentComponent(), c->getBounds());
        // The lane grid is read lane by lane, column by column, top to bottom: all its stops share the grid's own
        // top-left place (so the grid as a whole sits at its place in reading order) and then rank by that order.
        int y = area.getY();
        int x = area.getX();
        int laneRank = 0;
        if (cardBody_ != nullptr)
            if (const auto spot = synth::cardBodyLaneStopOf(*cardBody_, c)) {
                y = spot->gridY;
                x = spot->gridX;
                laneRank = 1 + (spot->lane * 100 + spot->column) * 100 + spot->row;
                if (spot->sync) // the button shares its control's place: after the control and its dot, but before a
                    afterOwner = spot->feelCell ? -1 : 2; // length knob (Sync, the knob, S T D)
            }
        // The drum pattern's controls stand round and over its grid: all share the view's place, in the view's own
        // order.
        if (const auto drum = std::find(drumStops.begin(), drumStops.end(), c); drum != drumStops.end()) {
            const auto place = getLocalPoint(drums, juce::Point<int>());
            x = place.x;
            y = place.y;
            laneRank = 1 + (int)(drum - drumStops.begin());
        }
        // The Parametric EQ's two lanes read like a lane grid: Main column first, then Out.
        if (const auto spot = eqLaneStop(c)) {
            x = spot->first.x;
            y = spot->first.y;
            laneRank = 1 + spot->second;
        }
        // The Compare button leads the row above the EQ curve, a pixel or so taller than the icons at its end.
        if (eqCompare_ != nullptr && c == eqCompare_->button() && spectrumToggle != nullptr)
            y = spectrumToggle->getY();
        // The mode row is one line: its pills sit a little lower than its combos, so read them all at its top.
        if (cardBody_ != nullptr)
            if (const auto band = synth::cardBodyModeRowBand(*cardBody_); band && band->contains(area.getCentreY()))
                y = band->getStart();
        // The header is one line too: the scope chip is shorter than the buttons beside it, so its top edge is lower.
        const bool inHeader = area.getY() < kHeaderHeight;
        // The jacks come after every body control and before the header's buttons, which close the cycle.
        const bool isJack = portAccessibles_.contains(c);
        return std::make_tuple(isJack ? 1 : inHeader ? 2 : 0, inHeader && !isJack ? 0 : y, x, laneRank, afterOwner);
    };
    std::stable_sort(stops.begin(), stops.end(),
                     [&key](juce::Component* a, juce::Component* b) { return key(a) < key(b); });
    return stops;
}

void ModuleComponent::focusForKeyboard(juce::Component* target) {
    if (target == nullptr)
        return;
    if (recordFocusForTest_)
        recordedFocus_ = target;
    else
        target->grabKeyboardFocus();
}

bool ModuleComponent::isOnKeyboardControl(const juce::Component* hit) {
    if (hit == nullptr || hit == this)
        return false;
    for (auto* stop : getKeyboardControls())
        if (stop == hit || stop->isParentOf(hit))
            return true;
    return false;
}

juce::Component* ModuleComponent::currentKeyboardFocus() const {
    return recordFocusForTest_ ? recordedFocus_.getComponent() : juce::Component::getCurrentlyFocusedComponent();
}

bool ModuleComponent::enterFromKeyboard() {
    const auto stops = getKeyboardControls();
    if (stops.empty())
        return false;
    focusForKeyboard(stops.front());
    return true;
}

// Only keys that arrive while focus is inside this card are acted on; everything else (Delete
// included) keeps bubbling to the canvas as before.
bool ModuleComponent::keyPressed(const juce::KeyPress& key) {
    auto* focused = currentKeyboardFocus();
    if (focused == nullptr || focused == this || !isParentOf(focused))
        return false;

    if (key == juce::KeyPress::escapeKey && isPluginTouchToAdd()) { // Esc ends "add by moving a control" first
        setPluginTouchToAdd(false);
        return true;
    }
    if (snapshotsCard_ != nullptr && snapshotsCard_->handleKey(key))
        return true;
    if (key == juce::KeyPress::escapeKey) {
        focusForKeyboard(&owner);
        return true;
    }

    if (auto* drums = synth::ui::drumSequencerViewOf(*this);
        drums != nullptr && key == juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, 0)) {
        drums->toggleRun();
        return true;
    }

    if (openModMenuFromKey(key, *focused))
        return true;

    // Option+arrows step to the neighbouring control, from a knob or grid that keeps the plain arrows too. A card with
    // the keys itself never gets here, so the canvas still moves it.
    const int step = synth::ui::optionStepDirection(key, focused);
    const bool tab = key.getKeyCode() == juce::KeyPress::tabKey;
    const auto mods = key.getModifiers();
    if (step == 0 && (!tab || mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()))
        return false;

    const auto stops = getKeyboardControls();
    if (stops.empty())
        return false;
    int index = -1;
    for (int i = 0; i < (int)stops.size(); ++i) {
        if (stops[(size_t)i] == focused) { // before a stop that holds it: a pattern grid holds its own tools
            index = i;
            break;
        }
        if (stops[(size_t)i]->isParentOf(focused))
            index = i;
    }
    const int count = (int)stops.size();
    if (step != 0) {
        if (index >= 0)
            focusForKeyboard(stops[(size_t)juce::jlimit(0, count - 1, index + step)]);
        return true;
    }
    const bool backward = mods.isShiftDown();
    // Stepping off either end leaves the card exactly as Escape does; a stop the card cannot place
    // (index < 0) enters at the first one.
    if (index >= 0 && (backward ? index == 0 : index == count - 1)) {
        focusForKeyboard(&owner);
        return true;
    }
    focusForKeyboard(stops[(size_t)(index < 0 ? 0 : index + (backward ? -1 : 1))]);
    return true;
}
