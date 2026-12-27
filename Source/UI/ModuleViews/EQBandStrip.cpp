// EQBandStrip.cpp -- see EQBandStrip.h.

#include "EQBandStrip.h"

#include "EQBandChip.h"
#include "EQBandKinds.h"
#include "ModuleViewAccessibility.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kChipH = 22;
constexpr int kGap = 6;
} // namespace

// One tween per chip key: a KeyedTween runs ONE clock for all its keys and a retarget restarts it, so chips sharing a
// tween would all slow down and stretch whenever another chip is retargeted (every step of a dot drag past neighbours).
// A tween is created on first use and kept (at most one per band, leaving band and the + chip).
struct EQBandStrip::Glide {
    Glide(juce::Component& ownerIn, std::function<void()> onDirtyIn)
        : owner(ownerIn)
        , onDirty(std::move(onDirtyIn)) {}

    KeyedRectTween& at(int key) {
        auto& slot = tweens[key];
        if (slot == nullptr) {
            slot = std::make_unique<KeyedRectTween>(owner);
            slot->forceAnimateForTest(forceAnimate);
            slot->onDirty = [this](juce::Rectangle<int>) { onDirty(); };
        }
        return *slot;
    }
    KeyedRectTween* find(int key) const {
        const auto it = tweens.find(key);
        return it == tweens.end() ? nullptr : it->second.get();
    }
    juce::Rectangle<float> offsetFor(int key) const {
        const auto* t = find(key);
        return t != nullptr ? t->offsetFor(key) : juce::Rectangle<float>();
    }
    juce::Rectangle<float> drawnAt(int key, juce::Rectangle<float> resting) const {
        return TweenMath<juce::Rectangle<float>>::add(resting, offsetFor(key));
    }
    void erase(int key) {
        if (auto* t = find(key))
            t->erase(key);
    }

    juce::Component& owner;
    std::function<void()> onDirty;
    std::map<int, std::unique_ptr<KeyedRectTween>> tweens;
    bool forceAnimate = false;
};

EQBandStrip::EQBandStrip(EQCurveComponent& curve)
    : curve_(curve)
    , glide_(std::make_unique<Glide>(*this, [this] { applyDrawnBounds(); }))
    , arrows_(*this) {
    setTitle("EQ bands");
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) { addTestModeState(into); });
    addChip_ = std::make_unique<Chip>(-1);
    addChip_->setContent("+", synth::eq::BandType::Peak, true, false, false);
    addChip_->setComponentID("eqAddBand");
    addChip_->setTitle("Add band");
    addChip_->liveTooltip = [this] {
        const auto key = EQCurveComponent::keyHint(curve_.getShortcutManager(), "eqAddBand");
        return juce::String("Add a band in the widest gap between the others") +
               (key.isEmpty() ? juce::String() : " (" + key + ")");
    };
    addChip_->onPress = [this] { curve_.addBandInLargestGap(); };
    addChip_->onArrow = [this](bool right) { stepChipFocus(kAddKey, right); };
    // The + chip hands on only the add key; every other band action needs a band.
    addChip_->onOtherKey = [this](const juce::KeyPress& key) {
        if (!curve_.matchesAction(key, "eqAddBand"))
            return false;
        curve_.addBandInLargestGap();
        return true;
    };
    addAndMakeVisible(*addChip_);
    makeIconButtons();
    makeDeleteCross();

    curve_.onSelectPastLast = [this] { addChip_->grabKeyboardFocus(); };
    curve_.addListener(this);
    refresh();
}

EQBandStrip::~EQBandStrip() {
    // Destroying a chip that holds focus hands focus to a sibling while the members are half destroyed.
    removeMouseListener(this);
    for (auto* chips : {&chips_, &leaving_})
        for (auto& [band, chip] : *chips)
            chip->onFocusChanged = nullptr;
    addChip_->onFocusChanged = nullptr;
    curve_.onSelectPastLast = nullptr;
    curve_.removeListener(this);
}

// Focus walks the chips as they are shown, the + chip last; it stops at both ends.
void EQBandStrip::stepChipFocus(int fromKey, bool right) {
    auto order = shownBandsInOrder();
    order.push_back(kAddKey);
    const auto at = std::find(order.begin(), order.end(), fromKey);
    if (at == order.end())
        return;
    const auto to =
        right ? (std::next(at) == order.end() ? at : std::next(at)) : (at == order.begin() ? at : std::prev(at));
    if (auto* chip = chipForKey(*to))
        chip->grabKeyboardFocus();
    if (*to != kAddKey && *to != fromKey)
        curve_.setSelectedBand(*to); // the selection follows the arrows; landing on + leaves it alone
}

// A key a focused chip does not own acts on the chip's band exactly as it does from the curve (Alt+arrows, width, S, T,
// Cmd+D, +, held glides, ...): the chip and its dot are the same band. A selection that already holds the band (several
// selected) is kept; otherwise the band becomes the selection. When the key moved the selection to another band (a
// digit, Shift+arrows, a duplicate), focus follows it to that band's chip. A key the curve does not use (Option+Down
// stepping on to the next control) puts the selection back, so passing over a chip never opens it.
bool EQBandStrip::forwardKeyToCurve(int band, const juce::KeyPress& key) {
    const auto selected = curve_.getSelectedBands();
    const int cursor = curve_.getSelectedBand();
    const bool picked = std::find(selected.begin(), selected.end(), band) == selected.end();
    if (picked)
        curve_.setSelectedBand(band);
    const bool used = curve_.keyPressed(key);
    if (!used && picked) {
        if (selected.size() > 1)
            curve_.setSelection(selected, cursor, cursor);
        else
            curve_.setSelectedBand(cursor);
    }
    const int now = curve_.getSelectedBand();
    if (used && now >= 0 && now != band)
        if (auto* chip = chipForKey(now))
            chip->grabKeyboardFocus();
    return used;
}

// Delete on a focused chip: the band goes, the selection and the keyboard focus move to the next chip.
// Deferred: the removal retires this very chip.
void EQBandStrip::deleteFromChip(int band) {
    juce::Component::SafePointer<EQBandStrip> self(this);
    juce::MessageManager::callAsync([self, band] {
        if (self == nullptr)
            return;
        if (self->curve_.getSelectedBands() == std::vector<int>{band})
            self->curve_.removeSelectedBands(true);
        else
            self->curve_.removeBand(band);
        const int now = self->curve_.getSelectedBand();
        if (auto* chip = self->chipForKey(now >= 0 ? now : kAddKey))
            chip->grabKeyboardFocus();
    });
}

// Right-click on a chip: the band's type menu (as T and a right-click on its dot), whose last row deletes the band. The
// menu acts on the selection, so the band is selected first.
void EQBandStrip::showChipMenu(int band) {
    if (chipMenuForTest) {
        chipMenuForTest(band);
        return;
    }
    curve_.setSelectedBand(band);
    if (auto* chip = chipForKey(band))
        curve_.showTypeMenu(chip->getScreenBounds());
}

// One power and one headphones button for the whole strip: they sit in whichever chip is selected, so a host can bind
// them (MIDI Learn on the power button) once and keep them however the selection moves.
void EQBandStrip::makeIconButtons() {
    power_ = std::make_unique<EQChipIconButton>("Band on");
    power_->setComponentID("eqChipPower");
    power_->setClickingTogglesState(false);
    power_->onClick = [this] { curve_.toggleBandOn(curve_.getSelectedBand()); };
    // A fixed text: a host's MIDI Learn adds its mapping line to it (MidiLearnableRegistry).
    power_->setTooltip("Switch this band on or off (Return, or Alt-click any chip)");
    solo_ = std::make_unique<EQChipIconButton>("Solo band");
    solo_->setComponentID("eqChipSolo");
    solo_->onClick = [this] { curve_.toggleSoloSelection(); };
    solo_->liveTooltip = [this] {
        const auto key = EQCurveComponent::keyHint(curve_.getShortcutManager(), "eqSolo");
        const auto what =
            curve_.getSelectedBands().size() > 1 ? "Solo the selected bands" : "Solo this band until you pick another";
        return juce::String(what) + (key.isEmpty() ? "" : " (" + key + ")");
    };
}

// The selected chip hosts the two buttons; every other chip, and the strip with nothing selected, holds none.
void EQBandStrip::hostIconButtons() {
    const int selected = curve_.getSelectedBand();
    auto* host = selected >= 0 ? chipForKey(selected) : nullptr;
    for (auto& [band, chip] : chips_)
        if (chip.get() != host)
            chip->host(nullptr, nullptr);
    for (auto& [band, chip] : leaving_)
        chip->host(nullptr, nullptr);
    if (host == nullptr) {
        power_->setVisible(false);
        solo_->setVisible(false);
        return;
    }
    const auto& band = curve_.getBands()[(size_t)selected];
    const juce::String n(selected + 1);
    power_->setToggleState(band.enabled, juce::dontSendNotification);
    power_->setTitle("Band " + n + " on");
    solo_->setToggleState(curve_.isSelectionSoloed(), juce::dontSendNotification);
    const int picked = (int)curve_.getSelectedBands().size();
    solo_->setTitle(picked > 1 ? "Solo " + juce::String(picked) + " bands" : "Solo band " + n);
    solo_->setEnabled(curve_.canSoloSelection());
    host->host(power_.get(), solo_.get());
    power_->setVisible(true);
    solo_->setVisible(true);
}

juce::Button& EQBandStrip::getPowerButton() const { return *power_; }
juce::Button& EQBandStrip::getSoloButton() const { return *solo_; }

KeyedRectTween* EQBandStrip::getGlideForTest(int key) const noexcept { return glide_->find(key); }

void EQBandStrip::forceAnimateForTest(bool force) {
    glide_->forceAnimate = force;
    for (auto& [key, tween] : glide_->tweens)
        tween->forceAnimateForTest(force);
}

bool EQBandStrip::isGlideAnimatingForTest() const {
    return std::any_of(glide_->tweens.begin(), glide_->tweens.end(),
                       [](const auto& e) { return e.second->isAnimating(); });
}

void EQBandStrip::stepGlideForTest(double ms) {
    for (auto& [key, tween] : glide_->tweens)
        tween->stepForTest(ms);
}

void EQBandStrip::completeGlideForTest() {
    for (auto& [key, tween] : glide_->tweens)
        tween->completeForTest();
}

void EQBandStrip::eqCurveChanged() { refresh(); }

void EQBandStrip::addTestModeState(juce::DynamicObject& into) const {
    juce::Array<juce::var> labels;
    for (const int band : shownBandsInOrder())
        if (const auto* chip = chipForKey(band))
            labels.add(chip->label());
    into.setProperty("chips", labels);
    // Band numbers of the chips shown switched off, and the band whose chip is drawn fully open (0 for none).
    juce::Array<juce::var> off;
    int open = 0;
    for (const int band : shownBandsInOrder())
        if (const auto* chip = chipForKey(band)) {
            if (!chip->isOn())
                off.add(band + 1);
            if (chip->openness() >= 1.0f)
                open = band + 1;
        }
    into.setProperty("offChips", off);
    into.setProperty("openChip", open);
    into.setProperty("selectedBand", curve_.getSelectedBand() + 1);
    into.setProperty("selectedCount", (int)curve_.getSelectedBands().size());
    // The curve beside the strip: its band count, the soloed bands (1-based; `soloBand` is the lowest, 0 for none), how
    // strongly the faintest of their rings shows and the most any other dot is dimmed (0..1), and the selected band's
    // values (0 when none is selected).
    const int solo = curve_.getSoloBand();
    juce::Array<juce::var> soloed;
    float dimmed = 0.0f;
    float ring = solo >= 0 ? 1.0f : 0.0f;
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
        if (curve_.isBandSoloed(b)) {
            soloed.add(b + 1);
            ring = juce::jmin(ring, curve_.getSoloLook(b).x);
        } else if (curve_.getBands()[(size_t)b].enabled) {
            dimmed = juce::jmax(dimmed, curve_.getSoloLook(b).y);
        }
    }
    into.setProperty("bandCount", curve_.getModule().getEnabledBandCount());
    into.setProperty("soloBand", solo + 1);
    into.setProperty("soloBands", soloed);
    into.setProperty("soloRing", (double)ring);
    into.setProperty("othersDimmed", (double)dimmed);
    const int sel = curve_.getSelectedBand();
    into.setProperty("freqHz", sel >= 0 ? (double)curve_.getBands()[(size_t)sel].freqHz : 0.0);
    into.setProperty("gainDb", sel >= 0 ? (double)curve_.getBands()[(size_t)sel].gainDb : 0.0);
    into.setProperty("q", sel >= 0 ? (double)curve_.getBands()[(size_t)sel].q : 0.0);
}

std::vector<int> EQBandStrip::shownBandsInOrder() const { return curve_.shownBandsInOrder(); }

std::vector<int> EQBandStrip::getChipBands() const { return shownBandsInOrder(); }

juce::Button* EQBandStrip::getChip(int band) const {
    const auto it = chips_.find(band);
    return it == chips_.end() ? nullptr : it->second.get();
}

juce::Button* EQBandStrip::getAddChip() const { return addChip_.get(); }

void EQBandStrip::setBadgedBands(std::vector<int> bands) {
    badged_ = std::move(bands);
    for (const auto& [band, chip] : chips_)
        chip->setCornerBadge(std::find(badged_.begin(), badged_.end(), band) != badged_.end());
}

EQBandStrip::Chip* EQBandStrip::chipForKey(int key) const {
    if (key == kAddKey)
        return addChip_.get();
    const auto it = chips_.find(key);
    return it == chips_.end() ? nullptr : it->second.get();
}

void EQBandStrip::makeDeleteCross() {
    cross_ = std::make_unique<EQChipDeleteCross>();
    cross_->setComponentID("eqChipDelete");
    cross_->onDelete = [this] { deleteFromCross(); };
    addChildComponent(*cross_);
    crossFade_ = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{cross_.get()});
    // The chips are the strip's children and their buttons its grandchildren: the pointer is followed from here.
    addMouseListener(this, true);
}

juce::Button& EQBandStrip::getDeleteCross() const { return *cross_; }

juce::Rectangle<int> EQBandStrip::crossBoundsFor(const Chip& chip) const {
    return {chip.getX() - kCrossOverhang, chip.getY() - kCrossOverhang, EQChipDeleteCross::kSize,
            EQChipDeleteCross::kSize};
}

// The chip, or its cross, under `point` (strip coordinates); -1 for none. The + chip has no band to delete.
int EQBandStrip::bandAt(juce::Point<int> point) const {
    if (cross_->isVisible() && crossBand_ >= 0 && cross_->getBounds().contains(point))
        return crossBand_;
    for (const auto& [band, chip] : chips_)
        if (chip->getBounds().contains(point))
            return band;
    return -1;
}

void EQBandStrip::followPointer(const juce::MouseEvent& e) {
    const int band = bandAt(e.getEventRelativeTo(this).getPosition());
    if (band >= 0 && band != hoverBand_)
        focusLeads_ = false; // the newest of pointer and keyboard wins
    hoverBand_ = band;
    updateCross();
}

// The overhang lies over the card and takes no click of its own, except where the cross is.
bool EQBandStrip::hitTest(int x, int y) {
    return (x >= kCrossOverhang && y >= kCrossOverhang) ||
           (cross_ != nullptr && cross_->isVisible() && cross_->getBounds().contains(x, y));
}

void EQBandStrip::mouseEnter(const juce::MouseEvent& e) { followPointer(e); }
void EQBandStrip::mouseMove(const juce::MouseEvent& e) { followPointer(e); }
void EQBandStrip::mouseExit(const juce::MouseEvent& e) { followPointer(e); }

void EQBandStrip::chipFocusChanged() {
    int focused = -1;
    for (const auto& [band, chip] : chips_)
        if (chip->hasKeyboardFocus(true))
            focused = band;
    if (focused >= 0 && focused != focusBand_)
        focusLeads_ = true;
    focusBand_ = focused;
    updateCross();
}

// Fades in on a chip, out when no chip asks for it. After a delete the chips slide under a still pointer: the cross
// stays away until they have landed, so one click deletes one band.
void EQBandStrip::updateCross() {
    if (cross_ == nullptr)
        return;
    if (settling_ && !deletePending_ && !isGlideAnimatingForTest())
        settling_ = false;
    int band = focusLeads_ && focusBand_ >= 0 ? focusBand_ : hoverBand_ >= 0 ? hoverBand_ : focusBand_;
    if (band >= 0 && chips_.find(band) == chips_.end())
        band = -1;
    if (settling_) {
        crossBand_ = -1;
        crossFade_->snapTo(false);
        return;
    }
    if (band >= 0) {
        if (band != crossBand_)
            crossFade_->snapTo(false); // on a new chip it fades in again, never jumps across
        crossBand_ = band;
        cross_->setTitle("Delete band " + juce::String(band + 1));
        cross_->setBounds(crossBoundsFor(*chips_.at(band)));
        cross_->toFront(false);
        crossFade_->setShown(true);
    } else {
        if (crossBand_ >= 0 && chips_.find(crossBand_) != chips_.end())
            cross_->setBounds(crossBoundsFor(*chips_.at(crossBand_)));
        crossFade_->setShown(false);
    }
}

// Deferred like the chip's Delete key: the removal retires the chip under the cross.
void EQBandStrip::deleteFromCross() {
    const int band = crossBand_;
    if (band < 0)
        return;
    const auto* chip = chipForKey(band);
    const bool hadFocus = chip != nullptr && chip->hasKeyboardFocus(true);
    settling_ = true;
    deletePending_ = true;
    hoverBand_ = -1;
    updateCross();
    juce::Component::SafePointer<EQBandStrip> self(this);
    juce::MessageManager::callAsync([self, band, hadFocus] {
        if (self == nullptr)
            return;
        self->deletePending_ = false;
        if (hadFocus)
            self->deleteFromChip(band);
        else
            self->curve_.removeBand(band);
        self->updateCross();
    });
}

// Chips fill a row left to right and wrap to the next when the next one would pass the edge. A row is filled by the
// chips' closed widths plus room to open its widest one, so which row a chip is on never depends on which is open.
std::vector<EQBandStrip::Place> EQBandStrip::layoutFor(int width) const {
    std::vector<Place> places;
    int x = 0;         // the next chip's place, from the widths as they are now
    int closedEnd = 0; // the same with every chip of the row closed
    int openExtra = 0; // the most any chip of the row grows by
    int y = 0;
    // + sits at the right edge of the first row and never moves; the band chips flow in the width left of it.
    const auto* add = chipForKey(kAddKey);
    const int addW = add != nullptr ? add->idealWidth() : 40;
    const int flowW = std::max(width - addW - kGap, 1);
    for (const int key : shownBandsInOrder()) {
        const auto* chip = chipForKey(key);
        const int closed = chip != nullptr ? chip->closedWidth() : 40;
        const int extra = chip != nullptr ? chip->openWidth() - closed : 0;
        if (closedEnd > 0 && closedEnd + closed + std::max(openExtra, extra) > flowW) {
            x = closedEnd = openExtra = 0;
            y += kChipH + kGap;
        }
        const int w = chip != nullptr ? chip->idealWidth() : closed;
        places.push_back({key, {kCrossOverhang + x, kCrossOverhang + y, w, kChipH}});
        x += w + kGap;
        closedEnd += closed + kGap;
        openExtra = std::max(openExtra, extra);
    }
    places.push_back({kAddKey, {kCrossOverhang + std::max(width - addW, 0), kCrossOverhang, addW, kChipH}});
    return places;
}

int EQBandStrip::heightForWidth(int width) const {
    int bottom = kChipH;
    for (const auto& place : layoutFor(std::max(width, 1)))
        bottom = std::max(bottom, place.bounds.getBottom() - kCrossOverhang);
    return bottom;
}

void EQBandStrip::refresh() {
    const auto& bands = curve_.getBands();
    const auto shown = shownBandsInOrder();

    for (auto it = chips_.begin(); it != chips_.end();) {
        if (std::find(shown.begin(), shown.end(), it->first) == shown.end()) {
            if (curve_.getChipHoveredBand() == it->first)
                curve_.setChipHoveredBand(-1); // the chip under the pointer is going: its readout goes with it
            // Out of the map before it is retired: retargeting repaints, and updateCross must not find a null chip.
            const int band = it->first;
            auto gone = std::move(it->second);
            it = chips_.erase(it);
            focusBand_ = hoverBand_ = -1;
            retireChip(band, std::move(gone));
            glide_->erase(band);
            resting_.erase(band);
        } else {
            ++it;
        }
    }
    for (const int b : shown) {
        auto& chip = chips_[b];
        if (chip == nullptr) {
            chip = std::make_unique<Chip>(b);
            chip->setComponentID("eqChip" + juce::String(b + 1));
            chip->onPress = [this, b] { curve_.setSelectedBand(b); };
            chip->onAltClick = [this, b] { curve_.toggleBandOn(b); };
            chip->onGlyphClick = [this, b] {
                if (auto* c = chipForKey(b))
                    curve_.showTypeMenu(c->getScreenBounds());
            };
            chip->onArrow = [this, b](bool right) { stepChipFocus(b, right); };
            chip->onContextMenu = [this, b] { showChipMenu(b); };
            chip->onDelete = [this, b] { deleteFromChip(b); };
            chip->onFocusChanged = [this] { chipFocusChanged(); };
            chip->onOtherKey = [this, b](const juce::KeyPress& key) { return forwardKeyToCurve(b, key); };
            chip->onKeyState = [this](bool down) { curve_.keyStateChanged(down); };
            chip->onHover = [this, b](bool over) { curve_.setChipHoveredBand(over ? b : -1); };
            chip->liveTooltip = [this, b] {
                const auto& now = curve_.getBands()[(size_t)b];
                return describeEqBand(b, eqBandTypeName(now.type), now.enabled, now.freqHz, now.gainDb, now.q) +
                       ". Alt-click: " + (now.enabled ? "off" : "on");
            };
            addAndMakeVisible(*chip);
        }
        const auto& band = bands[(size_t)b];
        const auto typeName = eqBandTypeName(band.type);
        chip->setContent(juce::String(b + 1) + " " + typeName, band.type, band.enabled, b == curve_.getSelectedBand(),
                         b == curve_.getSelectedBand() && curve_.isSelectionSoloed());
        chip->setCornerBadge(std::find(badged_.begin(), badged_.end(), b) != badged_.end());
        const auto title = describeEqBandChip(b, typeName, band.freqHz);
        if (chip->getTitle() != title)
            chip->setTitle(title);
    }
    hostIconButtons();
    placeChips(true);
}

// A chip whose band left shrinks into its own middle instead of vanishing; once it has landed it is deleted.
void EQBandStrip::retireChip(int band, std::unique_ptr<Chip> chip) {
    const auto drawn = chip->getBounds().toFloat();
    const auto centre = drawn.getCentre();
    const int key = kLeavingKeyBase + band;
    chip->setInterceptsMouseClicks(false, false);
    chip->setWantsKeyboardFocus(false);
    chip->setTitle({});
    glide_->at(key).retarget(key, drawn, juce::Rectangle<float>(centre.x, drawn.getY(), 0.0f, drawn.getHeight()));
    leaving_[band] = std::move(chip);
    leavingRest_[key] = juce::Rectangle<float>(centre.x, drawn.getY(), 0.0f, drawn.getHeight());
}

void EQBandStrip::pruneLeaving() {
    for (auto it = leaving_.begin(); it != leaving_.end();) {
        const int key = kLeavingKeyBase + it->first;
        if (glide_->offsetFor(key) == juce::Rectangle<float>()) {
            leavingRest_.erase(key);
            it = leaving_.erase(it);
        } else {
            ++it;
        }
    }
}

// Gives every chip its resting place for the current width. A chip that has moved glides from where it is drawn; a new
// chip grows out of its own middle.
void EQBandStrip::placeChips(bool animate) {
    const auto places = layoutFor(rowsWidth());
    const bool reflow = std::any_of(places.begin(), places.end(), [this](const Place& place) {
        const auto old = resting_.find(place.key);
        return old != resting_.end() && old->second.getY() != place.bounds.getY();
    });
    for (const auto& place : places) {
        auto* chip = chipForKey(place.key);
        if (chip == nullptr)
            continue;
        const auto oldRest = resting_.find(place.key);
        const auto target = place.bounds.toFloat();
        if (animate && getWidth() > 0 && oldRest == resting_.end()) {
            if (place.key != kAddKey) {
                const auto centre = target.getCentre();
                glide_->at(place.key).retarget(
                    place.key, juce::Rectangle<float>(centre.x, target.getY(), 0.0f, target.getHeight()), target);
            }
        } else if (animate && reflow && oldRest != resting_.end() &&
                   oldRest->second.getPosition() != place.bounds.getPosition()) {
            // A band added, removed or passing another can move a chip to another row: every chip that changes place
            // grows in at its new place from that place's right edge, and the rest only change width. Places never
            // overlap and widths change linearly, so no chip crosses another on any frame (gliding, a wrapping chip
            // would cross both rows).
            glide_->at(place.key).retarget(
                place.key, juce::Rectangle<float>(target.getRight(), target.getY(), 0.0f, target.getHeight()), target);
        } else if (animate && oldRest != resting_.end() && oldRest->second != place.bounds) {
            glide_->at(place.key).retarget(place.key, glide_->drawnAt(place.key, oldRest->second.toFloat()), target);
        } else if (!animate) {
            glide_->erase(place.key);
        }
        resting_[place.key] = place.bounds;
    }
    applyDrawnBounds();

    const int height = heightForWidth(rowsWidth());
    if (height != lastHeight_) {
        lastHeight_ = height;
        if (onPreferredHeightChanged)
            onPreferredHeightChanged();
    }
}

void EQBandStrip::applyDrawnBounds() {
    for (const auto& [band, chip] : leaving_)
        chip->setBounds(glide_->drawnAt(kLeavingKeyBase + band, leavingRest_[kLeavingKeyBase + band]).toNearestInt());
    pruneLeaving();
    for (const auto& [key, rest] : resting_) {
        auto* chip = chipForKey(key);
        if (chip == nullptr)
            continue;
        const auto drawn = glide_->drawnAt(key, rest.toFloat());
        chip->setBounds(drawn.toNearestInt());
    }
    updateCross();
}

void EQBandStrip::resized() { placeChips(false); }

} // namespace synth::ui
