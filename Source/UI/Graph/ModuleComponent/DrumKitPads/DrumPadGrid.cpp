// DrumPadGrid.cpp -- the pad grid: geometry, the pad faces, the sliding selection ring, the mouse and keys, and a
// sound dropped on one pad.
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.h"
#include "Modules/SamplerModule.h"
#include "UI/DrumMachine/DrumLanes.h"
#include "UI/Graph/ModuleComponent/ParkedDotMetrics.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/MarkFade.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Library/SoundBrowser/SoundDragPayload.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

using synth::drums::Pad;
using synth::drums::PadKind;

namespace {

constexpr float kCorner = 5.0f;
constexpr float kDot = 8.0f;
constexpr int kInset = 6;
constexpr int kNameBottomInset = 4; // the name's box stands this far above the tile's bottom edge
constexpr float kNameFont = 12.0f;

juce::String kindWords(const DrumKitModule& kit, int index) {
    switch (kit.pad(index).kind) {
    case PadKind::File:
        return "audio file";
    case PadKind::Instrument:
        return "instrument";
    case PadKind::Kit:
        return kit.padPlaysRecording(index) ? "kit sound" : "built-in sound";
    case PadKind::BuiltIn:
        break;
    }
    return "built-in sound";
}

// The mark a pad of this kind carries, or -1 for none.
int markOf(PadKind kind) {
    switch (kind) {
    case PadKind::File:
        return (int)DrumPadGrid::Mark::Wave;
    case PadKind::Instrument:
        return (int)DrumPadGrid::Mark::Keys;
    case PadKind::Kit:
    case PadKind::BuiltIn:
        break;
    }
    return -1;
}

// The file mark: one period of a wave.
void paintWaveMark(juce::Graphics& g, juce::Rectangle<float> r) {
    juce::Path wave;
    wave.startNewSubPath(r.getX(), r.getCentreY());
    for (int i = 1; i <= 12; ++i) {
        const float t = (float)i / 12.0f;
        wave.lineTo(r.getX() + t * r.getWidth(),
                    r.getCentreY() - std::sin(t * juce::MathConstants<float>::twoPi) * r.getHeight() * 0.5f);
    }
    g.strokePath(wave, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// The instrument mark: piano keys, three white keys in an outline with the two black keys filled from its top.
void paintKeysMark(juce::Graphics& g, juce::Rectangle<float> r) {
    constexpr float kStroke = 1.4f;
    const auto frame = r.reduced(kStroke * 0.5f);
    g.drawRoundedRectangle(frame, 1.0f, kStroke);
    const float blackWidth = frame.getWidth() * 0.22f;
    const float blackBottom = frame.getY() + frame.getHeight() * 0.58f;
    for (const float x : {frame.getX() + frame.getWidth() / 3.0f, frame.getRight() - frame.getWidth() / 3.0f}) {
        g.fillRect(juce::Rectangle<float>(x - blackWidth * 0.5f, frame.getY(), blackWidth, blackBottom - frame.getY()));
        g.fillRect(juce::Rectangle<float>(x - 0.5f, blackBottom, 1.0f, frame.getBottom() - blackBottom));
    }
}

} // namespace

// One pad to a screen reader: a button named after the pad. The grid paints it and takes its mouse and keys, so the
// grid stays one Tab stop.
class DrumPadGrid::Cell : public juce::Component {
public:
    Cell(DrumPadGrid& grid, int index)
        : grid_(grid)
        , index_(index) {
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
    }
    void paint(juce::Graphics& g) override { grid_.paintPad(g, index_, getLocalBounds()); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(
            *this, juce::AccessibilityRole::button,
            juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press,
                                                   [this] { grid_.pick(index_, true); }));
    }

private:
    DrumPadGrid& grid_;
    int index_;
};

int DrumPadGrid::heightFor(int count) {
    const int rows = (juce::jlimit(1, synth::drums::kMaxPads, count) + kColumns - 1) / kColumns;
    const int pad = count > kTallPadLimit ? kShortPad : kTallPad;
    return rows * pad + (rows - 1) * kGap;
}

DrumPadGrid::DrumPadGrid(DrumKitModule& kit)
    : kit_(kit) {
    setComponentID("drumPads");
    setTitle("Drum pads");
    colourGlide_ = std::make_unique<RestoredColourGlide>(*this);
    setWantsKeyboardFocus(true);
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        cells_[(size_t)i] = std::make_unique<Cell>(*this, i);
        addChildComponent(*cells_[(size_t)i]);
    }
    wireLights();
    refresh();
}

// The counters as the card finds them are old news: a project opening lights nothing.
void DrumPadGrid::wireLights() {
    lights_.read = [this](const HitLights::Emit& emit) {
        for (int i = 0; i < synth::drums::kMaxPads; ++i)
            emit(i, kit_.padHitWord(i));
    };
    lights_.onChanged = [this](int index) {
        if (isPadVisible(index))
            cells_[(size_t)index]->repaint();
        // Also for a shown pad: one revealed mid-fade must still put the hidden-pads line out.
        if (onHiddenLightChanged)
            onHiddenLightChanged();
    };
    lights_.rebaseline();
}

std::pair<float, juce::Colour> DrumPadGrid::hiddenLight() const {
    std::pair<float, juce::Colour> brightest{0.0f, juce::Colour()};
    for (const int i : lights_.litKeys())
        if (!isPadVisible(i) && lights_.level(i) > brightest.first)
            brightest = {lights_.level(i), padColour(i, kit_.pad(i))};
    return brightest;
}

DrumPadGrid::~DrumPadGrid() {
    slide_.stop();
    ringSlide_.stop();
    markFade_.stop();
}

juce::Component& DrumPadGrid::padCell(int index) {
    return *cells_[(size_t)juce::jlimit(0, synth::drums::kMaxPads - 1, index)];
}

bool DrumPadGrid::isPadVisible(int index) const noexcept { return slotOf(index) >= 0; }

// The place pad `index` has among the pads drawn, or -1 while it is not shown.
int DrumPadGrid::slotOf(int pad) const noexcept {
    const auto it = std::lower_bound(order_.begin(), order_.end(), pad);
    return it != order_.end() && *it == pad ? (int)(it - order_.begin()) : -1;
}

void DrumPadGrid::refresh() {
    const int count = kit_.padCount();
    const bool countChanged = count != count_;
    count_ = count;
    std::array<juce::Rectangle<int>, synth::drums::kMaxPads> before;
    for (int i = 0; i < synth::drums::kMaxPads; ++i)
        before[(size_t)i] = cells_[(size_t)i]->isVisible() ? cells_[(size_t)i]->getBounds() : juce::Rectangle<int>();
    auto shown = kit_.shownPads();
    const bool orderChanged = shown != order_;
    order_ = std::move(shown);
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        auto& cell = *cells_[(size_t)i];
        cell.setVisible(isPadVisible(i));
        if (isPadVisible(i))
            cell.setTitle(padTitle(i));
    }
    retargetMarks();
    refreshNotes();
    refreshColours();
    if (picked_ >= count_)
        pick(count_ - 1, false);
    if (countChanged || (orderChanged && !laidOut_)) {
        resized();
    } else if (orderChanged) {
        const bool animate = FadeVisibility::canAnimateIn(this) && getWidth() > 0;
        if (animate)
            startSlide(before);
        else
            resized();
    }
    laidOut_ = true;
    repaint();
}

void DrumPadGrid::refreshColours() {
    const bool restored = colourGlide_->takeRestore();
    bool changed = false;
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        auto& was = colours_[(size_t)i];
        const auto now = padColour(i, kit_.pad(i));
        if (was == now)
            continue;
        if (was.isTransparent()) // the first read: nothing was drawn
            colourGlide_->forget(i);
        else
            colourGlide_->note(i, was, now, restored);
        was = now;
        changed = true;
    }
    if (changed)
        repaint();
}

juce::Colour DrumPadGrid::drawnColour(int index) const {
    return colourGlide_->drawn(index, colours_[(size_t)juce::jlimit(0, synth::drums::kMaxPads - 1, index)]);
}

bool DrumPadGrid::openColourForKeyboardFocus() {
    if (!onPickColour || !isPadVisible(picked_))
        return false;
    onPickColour(picked_);
    return true;
}

juce::Rectangle<int> DrumPadGrid::padBounds(int index) const {
    const int slot = slotOf(index);
    if (slot < 0)
        return {};
    const int padH = order_.size() > (size_t)kTallPadLimit ? kShortPad : kTallPad;
    const auto area = padArea();
    const int padW = (area.getWidth() - (kColumns - 1) * kGap) / kColumns;
    const int row = slot / kColumns;
    const int col = slot % kColumns;
    // The last column takes the pixels the division leaves, so the grid's right edge lines up with the card's.
    const int x = col * (padW + kGap);
    const int w = col == kColumns - 1 ? area.getWidth() - x : padW;
    return {area.getX() + x, area.getY() + row * (padH + kGap), w, padH};
}

// The pad under the pointer is what an instrument pad's canvas mark follows (DrumKitPadsSection::refreshTargetMark).
// Pointing takes over from a pad picked by key.
// JUCE repeats a pointer report at the same spot when what is under a resting pointer repaints (a fake move); that is
// no pointing, so a key pick keeps the ring until the pointer really moves.
void DrumPadGrid::mouseMove(const juce::MouseEvent& e) {
    const bool sameSpot = lastPointer_ == e.getPosition();
    lastPointer_ = e.getPosition();
    if (pickedByKey_ && sameSpot)
        return;
    if (const int under = padAt(e.getPosition()); under != hovered_) {
        hovered_ = under;
        if (under >= 0)
            pickedByKey_ = false;
        if (onPointerOrFocusChanged)
            onPointerOrFocusChanged();
    }
}

void DrumPadGrid::mouseExit(const juce::MouseEvent&) {
    lastPointer_.reset();
    if (hovered_ < 0)
        return;
    hovered_ = -1;
    if (onPointerOrFocusChanged)
        onPointerOrFocusChanged();
}

void DrumPadGrid::focusGained(FocusChangeType) { repaint(); }

void DrumPadGrid::focusLost(FocusChangeType) {
    repaint();
    pickedByKey_ = false;
    if (onPointerOrFocusChanged)
        onPointerOrFocusChanged();
}

int DrumPadGrid::padAt(juce::Point<int> p) const {
    for (const int pad : order_)
        if (padBounds(pad).contains(p))
            return pad;
    return -1;
}

// The module an instrument pad reaches, or empty: not an instrument pad, or its module is gone.
juce::String DrumPadGrid::linkedModule(int index) const {
    return kit_.pad(index).kind == PadKind::Instrument && instrumentName ? instrumentName(index) : juce::String();
}

juce::String DrumPadGrid::padTitle(int index) const {
    auto words = kindWords(kit_, index);
    if (kit_.pad(index).kind == PadKind::Instrument) {
        const auto module = linkedModule(index);
        words << (module.isNotEmpty() ? ", plays " + module + " on your canvas" : juce::String(", removed, silent"));
    }
    const auto note = noteShown(index);
    return kit_.pad(index).name + " pad, " + words + (note.isEmpty() ? juce::String() : ", sounds " + note) + ", " +
           juce::String(slotOf(index) + 1) + " of " + juce::String(visibleCount());
}

juce::String DrumPadGrid::padTooltip(int index) const {
    const juce::String gestures = "click to play, Shift+click to pick without sound, right-click for its sound";
    if (kit_.pad(index).kind != PadKind::Instrument)
        return kit_.pad(index).name + ": " + gestures;
    const auto module = linkedModule(index);
    if (module.isEmpty())
        return kit_.pad(index).name + " was removed, so this pad is silent: right-click for another sound";
    return "Plays " + module + " on your canvas, no cable needed: " + gestures;
}

juce::String DrumPadGrid::getTooltip() {
    const int under = padAt(synth::ui::AppTooltipWindow::pointerIn(*this).roundToInt());
    return under >= 0 ? padTooltip(under) : "Drum pads: click a pad to play it, Shift+click to pick it without sound";
}

void DrumPadGrid::layoutCells() {
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        cells_[(size_t)i]->setAlpha(1.0f);
        cells_[(size_t)i]->setBounds(padBounds(i));
    }
}

void DrumPadGrid::resized() {
    if (sliding_ && getWidth() == slideWidth_) { // only the height changed (a row went): the pads keep sliding
        repaint();
        return;
    }
    slide_.stop();
    sliding_ = false;
    layoutCells();
    ringSlide_.stop();
    ringRect_ = padBounds(picked_).toFloat();
    repaint();
}

// ---- Pads leaving and coming back ----

// A pad that went shrinks over 110 ms (ease-in) while the pads after it slide up over 160 ms; one that came back
// grows in from its centre. Under Reduce Motion the pad fades in place over 80 ms and the others move at the end;
// with Animations Off (or off screen) refresh() lays out at once and never gets here.
void DrumPadGrid::startSlide(const std::array<juce::Rectangle<int>, synth::drums::kMaxPads>& before) {
    slide_.stop();
    slideReduced_ = prefersReducedMotion();
    bool any = false;
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        const auto from = before[(size_t)i].toFloat();
        const auto to = padBounds(i).toFloat();
        moves_[(size_t)i] = {from, to};
        if (from.isEmpty() && to.isEmpty())
            continue;
        any = true;
        if (to.isEmpty())
            cells_[(size_t)i]->setVisible(true); // leaving: it shrinks away before it goes
    }
    if (!any) {
        resized();
        return;
    }
    sliding_ = true;
    slideWidth_ = getWidth();
    ringSlide_.stop();
    if (!isPadVisible(picked_))
        ringRect_ = {};
    slide_.start(
        updater_, slideReduced_ ? kReducedMs : kSlideMs, [](float t) { return t; }, [this](float t) { stepSlide(t); },
        [this] { finishSlide(); });
}

void DrumPadGrid::stepSlide(float t) {
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        const auto [from, to] = moves_[(size_t)i];
        if (from.isEmpty() && to.isEmpty())
            continue;
        auto& cell = *cells_[(size_t)i];
        const auto scaled = [](juce::Rectangle<float> r, float k) {
            return r.withSizeKeepingCentre(r.getWidth() * k, r.getHeight() * k);
        };
        juce::Rectangle<float> rect;
        float alpha = 1.0f;
        if (to.isEmpty()) { // leaving
            const float shrink = easeInCubic(std::min(1.0f, t * (float)(kSlideMs / kShrinkMs)));
            rect = slideReduced_ ? from : scaled(from, 1.0f - shrink);
            alpha = slideReduced_ ? 1.0f - t : 1.0f;
        } else if (from.isEmpty()) { // coming back
            rect = slideReduced_ ? to : scaled(to, easeOutCubic(t));
            alpha = slideReduced_ ? t : 1.0f;
        } else {
            const float k = slideReduced_ ? 0.0f : easeOutCubic(t);
            rect = {from.getX() + (to.getX() - from.getX()) * k, from.getY() + (to.getY() - from.getY()) * k,
                    from.getWidth() + (to.getWidth() - from.getWidth()) * k,
                    from.getHeight() + (to.getHeight() - from.getHeight()) * k};
        }
        cell.setAlpha(alpha);
        cell.setBounds(rect.toNearestInt());
    }
    if (isPadVisible(picked_))
        ringRect_ = cells_[(size_t)picked_]->getBounds().toFloat();
    repaint();
}

void DrumPadGrid::finishSlide() {
    sliding_ = false;
    for (int i = 0; i < synth::drums::kMaxPads; ++i)
        cells_[(size_t)i]->setVisible(isPadVisible(i));
    layoutCells();
    ringRect_ = padBounds(picked_).toFloat();
    repaint();
}

// ---- Kind marks ----

float DrumPadGrid::markAlpha(int index, Mark mark) const noexcept {
    return markAlpha_[(size_t)juce::jlimit(0, synth::drums::kMaxPads - 1, index)][(size_t)mark];
}

// A pad whose kind changed fades its old mark out and its new mark in (110 / 160 ms, an 80 ms fade under Reduce
// Motion). One driver runs every pad's marks from the opacity they have now, so a change during a fade carries on from
// where it is; a refresh that changes no mark leaves a running fade alone. With Animations Off, off screen or before
// the first layout the marks land at once.
void DrumPadGrid::retargetMarks() {
    bool changed = false;
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        const int mark = markOf(kit_.pad(i).kind);
        for (int m = 0; m < kMarkCount; ++m) {
            const float target = m == mark ? 1.0f : 0.0f;
            changed = changed || target != markTarget_[(size_t)i][(size_t)m];
            markTarget_[(size_t)i][(size_t)m] = target;
        }
    }
    if (!changed)
        return;
    markFade_.stop();
    if (!laidOut_ || getWidth() <= 0 || !FadeVisibility::canAnimateIn(this)) {
        markAlpha_ = markTarget_;
        repaint();
        return;
    }
    markFrom_ = markAlpha_;
    markReduced_ = prefersReducedMotion();
    markFade_.start(
        updater_, markfade::durationMs(markReduced_), [](float t) { return t; }, [this](float t) { stepMarks(t); },
        [this] { stepMarks(1.0f); });
}

// The wave grows from its centre outward as it fades in and shrinks into the centre as it fades out, on the fade's own
// clock (so a mid-fade reversal turns round from where it is). Reduce Motion has the plain fade only.
float DrumPadGrid::waveReveal(int index) const noexcept { return markReduced_ ? 1.0f : markAlpha(index, Mark::Wave); }

juce::Rectangle<float> DrumPadGrid::waveRevealClip(juce::Rectangle<float> mark, float reveal) {
    const float width = mark.getWidth() * juce::jlimit(0.0f, 1.0f, reveal);
    return mark.withSizeKeepingCentre(width, mark.getHeight()).expanded(0.0f, 2.0f);
}

void DrumPadGrid::stepMarks(float t) {
    for (size_t i = 0; i < markAlpha_.size(); ++i)
        for (size_t m = 0; m < (size_t)kMarkCount; ++m)
            markAlpha_[i][m] =
                t >= 1.0f ? markTarget_[i][m] : markfade::alphaAt(markFrom_[i][m], markTarget_[i][m], t, markReduced_);
    repaint();
}

// ---- Picking and playing ----

void DrumPadGrid::pick(int index, bool play) {
    index = juce::jlimit(0, std::max(0, count_ - 1), index);
    picked_ = index;
    if (play) {
        kit_.auditionPad(index);
        auditioned_ = index;
        lights_.strike(index, synth::drums::kAuditionVelocity); // at once; the strike's own hit merges with it
    }
    moveRingTo(index, true);
    if (onPicked)
        onPicked(index, play);
}

// The ring slides to the new pad; under Reduce Motion or Animations Off it moves at once.
void DrumPadGrid::moveRingTo(int index, bool animate) {
    const auto target = padBounds(index).toFloat();
    if (!animate || ringRect_.isEmpty() || target.isEmpty() || prefersReducedMotion() ||
        !FadeVisibility::canAnimateIn(this)) {
        ringSlide_.stop();
        ringRect_ = target;
        repaint();
        return;
    }
    const auto from = ringRect_;
    ringSlide_.start(updater_, kRingSlideMs, easeOutCubic, [this, from, target](float t) {
        ringRect_ = {from.getX() + (target.getX() - from.getX()) * t, from.getY() + (target.getY() - from.getY()) * t,
                     from.getWidth() + (target.getWidth() - from.getWidth()) * t,
                     from.getHeight() + (target.getHeight() - from.getHeight()) * t};
        repaint();
    });
}

void DrumPadGrid::mouseDown(const juce::MouseEvent& e) {
    pickedByKey_ = false;
    const int index = padAt(e.getPosition());
    if (index < 0)
        return;
    if (e.mods.isPopupMenu()) {
        pick(index, false);
        if (onContextMenu)
            onContextMenu(index, false);
        return;
    }
    pick(index, !e.mods.isShiftDown());
}

bool DrumPadGrid::showContextMenuForKeyboardFocus() {
    if (count_ <= 0 || !onContextMenu)
        return false;
    onContextMenu(picked_, true);
    return true;
}

// ---- A sound dropped on a pad ----

// JUCE finds a drop target by hit-testing from the window down, then asks it with the drag's starting details (not
// the pointer's position here). So the gaps stop hit-testing while a sound is dragged: over a gap the drop goes to the
// card and on to the canvas, as it did before pads took sounds, and over a pad the grid takes it. The Sounds view
// ends its drag state on the release before the container drops, so the container's own drag counts too.
bool DrumPadGrid::hitTest(int x, int y) {
    if (declinesPress && declinesPress({x, y}))
        return false;
    if (isSoundDragLive())
        return padAt({x, y}) >= 0;
    // The ring room around the pads is not the grid's: a press there reaches the card and the canvas.
    return padArea().contains(x, y);
}

// Every container up the tree: the canvas has one of its own, and the Sounds view drags through the window's.
bool DrumPadGrid::isSoundDragLive() const {
    if (SoundDragState::isActive())
        return true;
    for (auto* c = getParentComponent(); c != nullptr; c = c->getParentComponent())
        if (auto* container = dynamic_cast<juce::DragAndDropContainer*>(c);
            container != nullptr && container->isDragAndDropActive() &&
            isSoundPayload(container->getCurrentDragDescription()))
            return true;
    return false;
}

// One audio file, from the Sounds view or the Finder, like a Sampler card's drop.
bool DrumPadGrid::isInterestedInFileDrag(const juce::StringArray& files) {
    return files.size() == 1 && SamplerModule::isSupportedAudioFile(juce::File(files[0]));
}

void DrumPadGrid::setDropTarget(int index) {
    if (index == dropTarget_)
        return;
    dropTarget_ = index;
    repaint();
    if (onDropTargetChanged)
        onDropTargetChanged();
}

void DrumPadGrid::fileDragEnter(const juce::StringArray&, int x, int y) { setDropTarget(padAt({x, y})); }

void DrumPadGrid::fileDragMove(const juce::StringArray&, int x, int y) { setDropTarget(padAt({x, y})); }

void DrumPadGrid::fileDragExit(const juce::StringArray&) { setDropTarget(-1); }

void DrumPadGrid::filesDropped(const juce::StringArray& files, int x, int y) {
    const int index = padAt({x, y});
    setDropTarget(-1);
    if (index < 0 || files.isEmpty())
        return;
    // The target outline just left; its ring takes over in place (same rectangle and stroke as paintDropOutlines) so
    // the ring never slides from the old pad.
    if (const auto here = padBounds(index).toFloat(); !here.isEmpty()) {
        ringSlide_.stop();
        ringRect_ = here;
    }
    pick(index, false);
    if (onFileDropped)
        onFileDropped(index, juce::File(files[0]));
}

// Left/Right step one pad, Up/Down one row, Home/End jump to the ends: all pick without a sound. Space and Return play
// the picked pad and H flips its Shown switch. Every other key, and any key with Cmd, Ctrl or Alt, passes on to the
// card and the app's shortcuts. The steps count the pads drawn, so a hidden pad is skipped.
bool DrumPadGrid::keyPressed(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;
    if (key.getTextCharacter() == 'h' || key.getTextCharacter() == 'H') {
        if (onToggleShown)
            onToggleShown(picked_);
        return true;
    }
    // A pad reached by key shows what an instrument pad plays as a pointed-at one does, until the pointer moves, a
    // click or the grid losing focus takes over (DrumKitPadsSection::refreshTargetMark): the last thing done wins, so a
    // pointer resting on another pad no longer counts until it moves again.
    const bool wasByKey = pickedByKey_;
    const int wasHovered = hovered_;
    pickedByKey_ = true;
    hovered_ = -1;
    if (!pickKey(key)) {
        pickedByKey_ = wasByKey;
        hovered_ = wasHovered;
        return false;
    }
    if ((!wasByKey || wasHovered >= 0) && onPointerOrFocusChanged)
        onPointerOrFocusChanged();
    return true;
}

bool DrumPadGrid::pickKey(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey) {
        pick(picked_, true);
        return true;
    }
    // The place of the picked pad among the pads drawn; a hidden one sits between its neighbours.
    const bool drawn = isPadVisible(picked_);
    const int here =
        drawn ? slotOf(picked_) : (int)(std::lower_bound(order_.begin(), order_.end(), picked_) - order_.begin());
    int slot = -1;
    if (code == juce::KeyPress::leftKey)
        slot = here - 1;
    else if (code == juce::KeyPress::rightKey)
        slot = drawn ? here + 1 : here;
    else if (code == juce::KeyPress::upKey)
        slot = here - kColumns;
    else if (code == juce::KeyPress::downKey)
        slot = drawn ? here + kColumns : here + kColumns - 1;
    else if (code == juce::KeyPress::homeKey)
        slot = 0;
    else if (code == juce::KeyPress::endKey)
        slot = visibleCount() - 1;
    else
        return false;
    if (visibleCount() == 0)
        return true;
    const int target = order_[(size_t)juce::jlimit(0, visibleCount() - 1, slot)];
    if (target != picked_)
        pick(target, false);
    return true;
}

// ---- Painting ----

// The tile's top band: the colour dot at its left, the kind mark at its right.
static juce::Rectangle<float> topBand(juce::Rectangle<int> tile) {
    return tile.reduced(kInset).removeFromTop(10).toFloat();
}

juce::Rectangle<float> DrumPadGrid::colourDotBounds(juce::Rectangle<int> tile) {
    const auto top = topBand(tile);
    return {top.getX(), top.getCentreY() - kDot * 0.5f, kDot, kDot};
}

// The kind mark at the top band's right: a wave for a file pad, piano keys for an instrument pad, each
// 12 px wide. On a short tile the keys stand lower than 12 px, to stay clear of a parked cable's dot.
juce::Rectangle<float> DrumPadGrid::kindMarkBounds(juce::Rectangle<int> tile, bool instrument) {
    const auto top = topBand(tile);
    const auto right = top.withLeft(top.getRight() - 12.0f);
    const float keys = tile.getHeight() < kTallPad ? 9.0f : 12.0f;
    return instrument ? right.withSizeKeepingCentre(12.0f, keys) : right.reduced(0.0f, 1.0f);
}

// A parked cable's dot stands on the tile's right edge, level with its middle.
juce::Rectangle<float> DrumPadGrid::parkedDotBounds(juce::Rectangle<int> tile) {
    return juce::Rectangle<float>(kParkedDotDiameter, kParkedDotDiameter)
        .withCentre({(float)tile.getRight() - kParkedEdgeMargin - kParkedDotDiameter * 0.5f, (float)tile.getCentreY()});
}

// The name's box, trimmed on the right where the parked dot stands beside the name's letters (a pixel kept clear), so
// the name never runs under the dot. The 12 px name sits centred in its 14 px box, so the letters leave the box's top
// and bottom pixel clear: on a tall tile the dot passes above them and the name keeps its full width; on a short tile
// (more than 16 pads) it is level with them. The grid does not know which pads have a dot, so every short tile trims.
juce::Rectangle<int> DrumPadGrid::nameBounds(juce::Rectangle<int> tile) {
    auto box = tile.reduced(kInset, 0).removeFromBottom(kNameBottomInset + 14).removeFromTop(14);
    const auto dot = parkedDotBounds(tile).expanded(1.0f);
    const auto letters = box.toFloat().reduced(0.0f, 1.0f);
    if (dot.getBottom() > letters.getY() && dot.getY() < letters.getBottom())
        box.setRight(juce::jmin(box.getRight(), (int)std::floor(dot.getX())));
    return box;
}

void DrumPadGrid::paintPad(juce::Graphics& g, int index, juce::Rectangle<int> area) const {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto& pad = kit_.pad(index);
    const auto r = area.toFloat().reduced(0.5f);
    g.setColour(c.surfaceHi);
    g.fillRoundedRectangle(r, kCorner);
    g.setColour(c.border);
    g.drawRoundedRectangle(r, kCorner, 1.0f);
    const float lit = lights_.level(index);
    paintHitLight(g, r, kCorner, c.surfaceHi, drawnColour(index), {c.textPrimary}, lit);

    if (lit > 0.0f) { // a surface halo keeps the dot apart from a pad lit in its own colour
        g.setColour(c.surfaceHi);
        g.fillEllipse(colourDotBounds(area).expanded(1.5f));
    }
    g.setColour(drawnColour(index));
    g.fillEllipse(colourDotBounds(area));
    if (const float a = markAlpha(index, Mark::Wave); a > 0.0f) {
        g.setColour(c.accent.withMultipliedAlpha(a));
        const auto wave = kindMarkBounds(area, false);
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(waveRevealClip(wave, waveReveal(index)).getSmallestIntegerContainer());
        paintWaveMark(g, wave);
    }
    if (const float a = markAlpha(index, Mark::Keys); a > 0.0f) {
        g.setColour(c.accent.withMultipliedAlpha(a));
        paintKeysMark(g, kindMarkBounds(area, true));
    }

    g.setColour(c.textPrimary);
    g.setFont(synth::theme::AppLookAndFeel::uiFont(kNameFont));
    g.drawText(pad.name, nameBounds(area), juce::Justification::centredLeft, true);
    paintNote(g, index, area);
}

// The picked pad's accent ring (sliding between pads) and, while the grid holds keyboard focus, the focus ring
// outside it.
void DrumPadGrid::paintOverChildren(juce::Graphics& g) {
    if (count_ <= 0)
        return;
    const auto& c = synth::theme::themeOf(*this).colors;
    if (!ringRect_.isEmpty()) { // none while the picked pad is hidden
        g.setColour(c.accent);
        g.drawRoundedRectangle(ringRect_.reduced(1.0f), kCorner, 2.0f);
        if (lights_.level(picked_) > 0.0f) { // a surface band keeps the ring apart from the light inside it
            g.setColour(c.surfaceHi);
            g.drawRoundedRectangle(ringRect_.reduced(2.5f), kCorner - 1.0f, 1.0f);
        }
    }
    paintDropOutlines(g);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, kCorner);
}

// While a sound is dragged every pad gets a faint outline; the pad under the pointer gets the accent one.
void DrumPadGrid::paintDropOutlines(juce::Graphics& g) const {
    if (!isShowingSoundOutline())
        return;
    const auto& c = synth::theme::themeOf(*this).colors;
    for (int i = 0; i < count_; ++i) {
        const bool target = i == dropTarget_;
        g.setColour(target ? c.accent : c.accent.withAlpha(0.35f));
        // The target's outline is the picked ring's own rectangle and stroke, so a drop turns it into the ring unseen.
        g.drawRoundedRectangle(padBounds(i).toFloat().reduced(1.0f), kCorner, target ? 2.0f : 1.0f);
    }
}

// ---- Screen reader and test mode ----

std::unique_ptr<juce::AccessibilityHandler> DrumPadGrid::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

void DrumPadGrid::addTestModeState(juce::DynamicObject& into) const {
    juce::StringArray colours;
    for (const int i : order_)
        colours.add(juce::String(i + 1) + ":" + padColour(i, kit_.pad(i)).toDisplayString(false));
    into.setProperty("padColours", colours.joinIntoString(","));
    juce::StringArray notes; // "pad:note", with a * where the song key moved it
    for (const int i : order_)
        if (noteShown(i).isNotEmpty())
            notes.add(juce::String(i + 1) + ":" + noteShown(i) + (noteMoved(i) ? "*" : ""));
    into.setProperty("padNotes", notes.joinIntoString(","));
    into.setProperty("padCount", count_);
    into.setProperty("visiblePads", visibleCount());
    into.setProperty("pickedPad", picked_ + 1);
    // auditionedPad is the last pad this grid asked to play; lastPlayedPad, padHits ("pad:count" for every pad ever
    // struck) and litPads come from the audio thread.
    juce::StringArray hits, lit;
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        if (const auto count = synth::drums::padHitCount(kit_.padHitWord(i)); count > 0)
            hits.add(juce::String(i + 1) + ":" + juce::String(count));
        if (lights_.level(i) > 0.0f)
            lit.add(juce::String(i + 1));
    }
    into.setProperty("padHits", hits.joinIntoString(","));
    into.setProperty("litPads", lit.joinIntoString(","));
    into.setProperty("auditionedPad", auditioned_ + 1);
    into.setProperty("lastPlayedPad", kit_.lastPlayedPad() + 1);
    const auto& pad = kit_.pad(picked_);
    into.setProperty("pickedName", pad.name);
    into.setProperty("pickedKind", kindWords(kit_, picked_));
    into.setProperty("pickedTitle", padTitle(picked_));
    into.setProperty("pickedTooltip", padTooltip(picked_));
    into.setProperty("pickedSound", pad.sound);
    into.setProperty("soundOutline", isShowingSoundOutline());
    into.setProperty("dropTargetPad", dropTarget_ + 1);
    into.setProperty("markFading", isMarkFading());
    const float marked = std::max(markAlpha(picked_, Mark::Wave), markAlpha(picked_, Mark::Keys));
    into.setProperty("pickedMarkPercent", juce::roundToInt(marked * 100.0f));
    into.setProperty("pickedWavePercent", juce::roundToInt(markAlpha(picked_, Mark::Wave) * 100.0f));
    into.setProperty("pickedWaveRevealPercent", juce::roundToInt(waveReveal(picked_) * 100.0f));
    into.setProperty("ringLeft", ringRect_.getX());
    if (addAreaTestState)
        addAreaTestState(into);
}

void DrumPadGrid::setUndoManager(AppUndoManager* undo) { colourGlide_->setUndoManager(undo); }

} // namespace synth::ui
