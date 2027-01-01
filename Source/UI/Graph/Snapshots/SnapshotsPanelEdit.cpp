// SnapshotsPanelEdit.cpp -- what the snapshots panel does to the list, and how it follows the list and the ring.
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotListAdapter.h"
#include "SnapshotPanels.h"
#include "SnapshotsCard.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModuleComponent/MorphStripModulation.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kFirstX = 0.2f, kFirstY = 0.5f;
constexpr float kFarEnough = 0.3f; // the mirrored place of the second dot is used from this far off the first
constexpr double kFlashMs = 600.0;
} // namespace

SnapshotsPanel::~SnapshotsPanel() { detach(alive_); }

/** A freed parameter must not be touched, so its attachment is given up instead of detached. */
void SnapshotsPanel::detach(bool processorAlive) {
    if (!alive_)
        return;
    alive_ = false;
    for (auto& attachment : attachments_)
        if (processorAlive)
            attachment.reset();
        else
            (void)attachment.release();
    if (processorAlive)
        depthAttachment_.reset();
    else
        (void)depthAttachment_.release();
    controller_->getFollowPump().stop();
    controller_->onFollowFrame = nullptr;
}

void SnapshotsPanel::takeOver(const SnapshotsPanel& old) {
    mapFade_.snapTo(old.mapFade_.isShown());
    hintFade_.snapTo(old.hintFade_.isShown());
    knobFade_->snapTo(old.knobFade_->isShown());
    depthFade_->snapTo(old.depthFade_->isShown());
    status_.setText(old.status_.getText(), juce::dontSendNotification);
    statusFade_.snapTo(old.statusFade_.isShown());
    leftOut_.setText(old.leftOut_.getText(), juce::dontSendNotification);
    leftOutFade_.snapTo(old.leftOutFade_.isShown());
    setPointer(old.pointerLeft_, old.pointerY_);
}

std::pair<int, int> SnapshotsPanel::focusedStop() {
    const auto stops = tabStops();
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    for (size_t i = 0; i < stops.size(); ++i)
        if (focused != nullptr && (stops[i] == focused || stops[i]->isParentOf(focused)))
            return {(int)i, (int)stops.size()};
    return {-1, (int)stops.size()};
}

void SnapshotsPanel::focusStop(std::pair<int, int> stop) {
    const auto stops = tabStops();
    const auto [index, count] = stop;
    if (const bool isAdd = index == 0 && add_.isEnabled(); isAdd || (index >= 0 && count == (int)stops.size()))
        stops[(size_t)index]->grabKeyboardFocus();
    else
        focusMap();
}

void SnapshotsPanel::wireMap() {
    adapter_ = std::make_unique<SnapshotListAdapter>(owner_.module(), owner_.snapshots(), owner_.undo(),
                                                     SnapshotPanels::graphOf(owner_.editor()));
    adapter_->setApplicationProperties(owner_.appProperties());
    adapter_->cardName = [this] { return owner_.title(); };
    adapter_->removeAll = [this] { owner_.removeAll(); };
    controller_ = std::make_unique<ShapeMapController>(map_, *adapter_);
    auto& snapshots = owner_.snapshots();
    controller_->onSelect = [this, &snapshots](int index) {
        snapshots.setSelected(index);
        syncStatus();
    };
    controller_->onChanged = [this] {
        if (owner_.rebind()) // the last delete took the map, and this panel, away
            return;
        sync();
        owner_.followNow();
        owner_.syncButton();
    };
    controller_->onFollowFrame = [this] { pushStripModulation(); };
    map_.onCursorSelected = [this, &snapshots](bool selected) {
        if (selected)
            snapshots.setSelected(-1);
        syncStatus();
    };
    // The ring moved by hand: the card's knobs start toward their new places on the same frame.
    const auto followedBy = [this](auto& callback) {
        callback = [this, before = std::move(callback)](auto... args) {
            before(args...);
            owner_.followNow();
        };
    };
    followedBy(map_.onCursorMoved);
    followedBy(map_.onDepthMoved);
    map_.onAddAt = [this](float x, float y) { addSnapshot(juce::Point<float>(x, y)); };
    map_.onInsertAfterDot = [this](int index) {
        const auto& dots = map_.getDots();
        const int count = (int)dots.size();
        if (index < 0 || index + 1 >= count)
            return addSnapshot(freeSpot());
        const auto& a = dots[(size_t)index];
        const auto& b = dots[(size_t)index + 1];
        return addSnapshot(juce::Point<float>((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f));
    };
    map_.setShortcuts([this] { return owner_.shortcuts(); });
    map_.setEditItemShown(false);
    map_.setShowLabels(true);
    map_.showMenu = [this](juce::PopupMenu& menu, juce::Rectangle<int> area) {
        owner_.showMenu(menu, map_.menuOpenedFromKeyboard() ? std::optional(area) : std::nullopt);
    };
    map_.onStripMenu = [this](MorphMap::Axis axis, juce::Rectangle<int> area) {
        if (const int index = (int)axis - 1; index >= 0 && index < kAxes)
            owner_.showParamMenu(params_[(size_t)index], area);
    };
    map_.onNotice = [this](const juce::String& text) {
        if (owner_.editor().onStatusMessage)
            owner_.editor().onStatusMessage(text);
    };
}

// ---- adding ----

/** The candidate on a 5 x 5 grid furthest from every dot. */
juce::Point<float> SnapshotsPanel::freeSpot() const {
    juce::Point<float> best{0.5f, 0.5f};
    float bestDistance = -1.0f;
    for (int gy = 0; gy < 5; ++gy)
        for (int gx = 0; gx < 5; ++gx) {
            const juce::Point<float> at{0.1f + 0.2f * (float)gx, 0.1f + 0.2f * (float)gy};
            float nearest = 10.0f;
            for (const auto& dot : map_.getDots())
                nearest = juce::jmin(nearest, at.getDistanceFrom({dot.x, dot.y}));
            if (nearest > bestDistance + 1.0e-4f) {
                bestDistance = nearest;
                best = at;
            }
        }
    return best;
}

/** The first lands left of the middle and the second across from it, so the pair gives the ring a long way to go;
    later ones land under the ring, or in a free spot while it sits on a dot. */
juce::Point<float> SnapshotsPanel::placeForNew() const {
    const auto& dots = map_.getDots();
    if (dots.empty())
        return {kFirstX, kFirstY};
    if (dots.size() == 1) {
        const juce::Point<float> first{dots[0].x, dots[0].y}, across{1.0f - dots[0].x, dots[0].y};
        return across.getDistanceFrom(first) >= kFarEnough ? across : freeSpot();
    }
    for (int i = 0; i < (int)dots.size(); ++i)
        if (controller_->ringSitsOn(i))
            return freeSpot();
    return adapter_->getCursor();
}

/** A snapshot always holds the knobs as they are and the ring goes to it, so adding one never changes the sound. With
    one snapshot nothing blends yet, so the ring moves first: moved afterwards it would start from the first dot. */
int SnapshotsPanel::addSnapshot(std::optional<juce::Point<float>> at) {
    const auto place = at.value_or(placeForNew());
    if (!owner_.hasKnobs()) {
        if (map_.onNotice)
            map_.onNotice(owner_.cannotSaveTip());
        return -1;
    }
    if (owner_.addFirst(place))
        return 0;
    const float depth = owner_.snapshots().restingRing()[2];
    const bool blending = owner_.snapshots().isBlending();
    if ((int)adapter_->getShapes().size() >= adapter_->getMaxShapes()) {
        if (map_.onNotice)
            map_.onNotice("No room for another snapshot");
        return -1;
    }
    adapter_->beginEdit();
    if (!blending)
        adapter_->setCursor(place);
    const int index = controller_->addShapeAt(place.x, place.y, [depth](ShapeItem& item) {
        if (item.position.size() > 2)
            item.position[2] = depth;
    });
    if (blending) {
        SliderGlideBracket knobs; // the ring glides there, and its knobs turn with it
        adapter_->setCursor(place);
        knobs.hold();
        knobs.release();
    }
    adapter_->endEdit();
    map_.setCursor(place.x, place.y, blending);
    sync();
    owner_.followNow();
    owner_.syncButton();
    return index;
}

// ---- following ----

void SnapshotsPanel::sync(bool animate) {
    if (!alive_)
        return;
    const bool hadKeys = hasKeyboardFocus(true);
    auto& snapshots = owner_.snapshots();
    seenGeneration_ = snapshots.generation();
    seen3D_ = snapshots.is3D();
    const auto count = snapshots.list().size();
    const bool blending = snapshots.isBlending();
    const bool depthShown = blending && seen3D_;
    title_.setText(owner_.title() + " snapshots", juce::dontSendNotification);
    title_.setTooltip(title_.getText());
    if (knobFade_->isShown() != blending || depthFade_->isShown() != depthShown)
        owner_.cableEndsWillMove(); // a cable on a knob that goes heads for the button, and back
    const bool ends = knobFade_->isShown() != blending || depthFade_->isShown() != depthShown;
    const auto show = [animate](FadeVisibility& fade, bool shown) {
        if (animate)
            fade.setShown(shown);
        else
            fade.snapTo(shown);
    };
    controller_->refreshIfStale();
    map_.set3D(depthShown, animate);
    if (map_.getSelected() != snapshots.selected())
        map_.setSelected(snapshots.selected());
    // Hiding a control at once (no animations) makes JUCE pass the keys to any other one before rescueKeys looks.
    const juce::Component::SafePointer<juce::Component> held(juce::Component::getCurrentlyFocusedComponent());
    map_.setWantsKeyboardFocus(count > 0); // an empty map is on its way out and must not take the keys back
    show(mapFade_, count > 0);
    show(hintFade_, count == 0);
    show(*knobFade_, blending);
    show(*depthFade_, depthShown);
    const bool full = (int)count >= adapter_->getMaxShapes();
    seenKnobs_ = owner_.hasKnobs();
    add_.setEnabled(!full && seenKnobs_);
    setButtonTooltip(add_, !seenKnobs_ ? owner_.cannotSaveTip()
                           : full      ? "The map holds no more snapshots: delete one first"
                                       : "Save the knobs as they are now as a dot on the map");
    syncStatus();
    pushStripModulation();
    if (ends) {
        syncModDots();
        owner_.cableEndsMoved();
    }
    syncLeftOut(animate);
    syncNotes(animate);
    if (hadKeys)
        rescueKeys(held);
}

// Which dot a knob edit goes to, in words.
void SnapshotsPanel::syncStatus() {
    const auto& snapshots = owner_.snapshots();
    juce::String text;
    if (snapshots.list().size() == 1)
        text = "Turn a knob, add another";
    else if (const int target = snapshots.editTarget(); target >= 0 && target < (int)snapshots.list().size())
        text = "Knobs edit " + snapshots.list()[(size_t)target].name;
    // The line fades in and out with what it is about; on its way out it keeps its words.
    statusFade_.setShown(text.isNotEmpty());
    if (text.isEmpty() || status_.getText() == text)
        return;
    status_.setText(text, juce::dontSendNotification);
    status_.setTooltip(text);
}

void SnapshotsPanel::flash(int index) {
    flashed_ = index;
    flashUntilMs_ = AutomatedMarkerFade::nowMs() + kFlashMs;
    flash_.setShown(true);
}

void SnapshotsPanel::poll() {
    if (!alive_)
        return;
    const auto& snapshots = owner_.snapshots();
    const auto leftOut = owner_.leftOut();
    if (snapshots.generation() != seenGeneration_ || snapshots.is3D() != seen3D_ ||
        leftOut.line + leftOut.tooltip != seenLeftOut_ || owner_.hasKnobs() != seenKnobs_)
        sync();
    if (whyNotesShareTheRing() != notesBlocked_)
        sync(); // Poly or the Filter's type changed: no part of the list
    if (flash_.isShown() && AutomatedMarkerFade::nowMs() > flashUntilMs_)
        flash_.setShown(false);
    syncStatus();
    pushStripModulation();
    controller_->pollCursor();
    syncModDots();
    refreshMarks();
}

void SnapshotsPanel::pushStripModulation() {
    if (!alive_)
        return;
    auto& editor = owner_.editor();
    const auto node = owner_.nodeId();
    static constexpr MorphMap::Axis axes[] = {MorphMap::Axis::X, MorphMap::Axis::Y, MorphMap::Axis::Z};
    for (int axis = 0; axis < kAxes; ++axis)
        map_.setStripModulation(axes[axis], isKnobShown(axis)
                                                ? morphStripModulation(editor, node, params_[(size_t)axis],
                                                                       owner_.snapshots().channelFor(axis))
                                                : std::vector<MorphMap::StripModulation>{});
}

bool SnapshotsPanel::reflect(const juce::AudioProcessorParameter& param, float normalized) {
    for (int axis = 0; axis < kAxes; ++axis)
        if (params_[(size_t)axis] == &param) {
            knobs_[(size_t)axis]->setValue(params_[(size_t)axis]->convertFrom0to1(normalized),
                                           juce::dontSendNotification);
            return true;
        }
    return false;
}

} // namespace synth::ui
