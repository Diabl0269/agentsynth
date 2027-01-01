// ShapeListEditor.cpp -- the shape editor window's content: layout, selection, the curve editor wiring and the
// buttons. The chips are in ShapeListEditorInternal.h.
#include "ShapeListEditor.h"
#include "Formula/ShapeFormulaRow.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "PitchGridRows.h"
#include "ShapeDrawing.h"
#include "ShapeDropCurve.h"
#include "ShapeListEditorInternal.h"
#include "ShownShapeCurve.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/CurveEditor/CurveGrid.h"
#include "UI/ModuleViews/FilterSpectrumAnalyser.h"
#include "UI/Settings/AccountButtonStyle.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace synth::ui {

std::optional<curvegrid::AxisGuides> ShapeListAdapter::getAxisGuides() const { return std::nullopt; }

namespace {
constexpr int kMargin = 14;
constexpr int kGap = 8;
constexpr int kMapSize = 340;
constexpr int kButtonHeight = 28;
constexpr int kToolbarHeight = 26;
constexpr float kMinButtonPad = ShapeDrawPenButton::kMinSidePad; // Windows fonts need only 3 in the Ring row
constexpr float kMaxButtonPad = 14.0f;
constexpr int kPollHz = 10;
constexpr int kStatusHeight = 36;
constexpr juce::uint32 kStatusShowMs = 4000;

void styleButton(juce::TextButton& button, const juce::String& explanation) {
    button.setTitle(button.getButtonText());
    setButtonTooltip(button, explanation);
}

juce::String curveDescription(const ShapeListAdapter& adapter) {
    return adapter.getPreferenceKind() == "lfo" ? "Waveform of the LFO shape"
                                                : "Frequency response curve of the filter shape";
}
} // namespace

/** A 1x1 child that tells test mode what the spectrum behind the curve shows. */
class ShapeListEditor::SpectrumStateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit SpectrumStateProbe(const ShapeListEditor& owner)
        : owner_(owner) {
        setComponentID("shapeSpectrumState");
        setInterceptsMouseClicks(false, false);
        setSize(1, 1);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        const float peak = owner_.spectrumPeakDbForTest();
        into.setProperty("spectrumShown",
                         owner_.spectrumToggle_ != nullptr && owner_.spectrumToggle_->getToggleState());
        into.setProperty("spectrumPeakDb", (double)peak);
        into.setProperty("spectrumAtFloor", peak <= FilterSpectrumAnalyser::kMinDb + 0.01f);
        into.setProperty("curvePoints", owner_.curve_.getModel().getNumNodes());
    }

private:
    const ShapeListEditor& owner_;
};

ShapeListEditor::ShapeListEditor(std::shared_ptr<ShapeListAdapter> adapter, int selected)
    : adapter_(std::move(adapter))
    , controller_(map_, *adapter_)
    , curveOwned_(std::make_unique<ShapeDropCurveEditor>())
    , curve_(*curveOwned_) {
    setComponentID("shapeListEditor");
    setTitle(adapter_->getWindowTitle());
    setWantsKeyboardFocus(false);
    setOpaque(true); // paint() fills every pixel

    map_.setShowLabels(true);
    map_.setWheelChangesDepth(true); // nothing under a window pans, so the wheel is free for depth
    addAndMakeVisible(map_);
    map_.setExplicitFocusOrder(1);

    chips_ = std::make_unique<ChipStrip>(*this);
    addAndMakeVisible(*chips_);
    chips_->setExplicitFocusOrder(2);

    curve_.setTitle("Shape curve");
    refreshCurveTooltip();
    curve_.setVisibleRangeOverride(1.0);
    curve_.setZeroSegmentPx(0.0f);
    curve_.setTimeLabelFormatter([](double) { return juce::String(); });
    curve_.setAxisGuides(adapter_->getAxisGuides());
    curve_.setFillBaselineLevel(adapter_->getReferenceLevel());
    addAndMakeVisible(curve_);
    curve_.setZoomEnabled(true);
    zoomBar_.attachTo(*curve_.getZoomView());
    addAndMakeVisible(zoomBar_);
    curve_.onInsertRefused = [this](const juce::String& why) { showStatus(why); };
    shownCurve_ = std::make_unique<ShownShapeCurve>(curve_, controller_, *adapter_);
    shownCurve_->setDescription(curveDescription(*adapter_));
    shownCurve_->onGesture = [this](bool open) {
        if (open)
            finishTyping();
        else
            showFormula();
    };
    shownCurve_->onEdited = [this] {
        shapes_ = adapter_->getShapes();
        lastGeneration_ = adapter_->getGeneration();
    };

    styleButton(addButton_, "A new shape in a free spot on the map");
    drawButton_.setComponentID("shapeToolButton");
    styleButton(drawButton_, {}); // updatePenButton gives it the tooltip of the pen state
    styleButton(doneButton_, actiontext::kDoneCloseWindowTip);
    int order = 3;
    buildToolbar(order);
    curve_.setExplicitFocusOrder(order++);
    std::vector<juce::TextButton*> buttons{&addButton_, &duplicateButton_, &renameButton_, &pickShapeButton_,
                                           &drawButton_};
    if (pitchRows_ != nullptr)
        buttons.push_back(&ringButton_);
    for (auto* b : {&saveShapeButton_, &deleteButton_, &doneButton_})
        buttons.push_back(b);
    for (auto* b : buttons) {
        b->setExplicitFocusOrder(order++);
        addAndMakeVisible(*b);
    }
    applyDestructiveLook(deleteButton_);
    addButton_.onClick = [this] { controller_.addShapeInFreeSpot(); };
    duplicateButton_.onClick = [this] { controller_.duplicateShape(selected_); };
    deleteButton_.onClick = [this] { controller_.deleteShape(selected_); };
    renameButton_.onClick = [this] { map_.beginRename(selected_); };
    pickShapeButton_.setTriggeredByPopupMenuClicks(true);
    pickShapeButton_.onClick = [this] { openPickShapeMenu(); };
    drawButton_.onClick = [this] { openDrawFlyout(); };
    drawButton_.onOpenMenu = [this] { openDrawFlyout(); };
    drawButton_.onHoldReleased = [this](juce::Point<int> screenPoint) {
        if (auto* flyout = dynamic_cast<DrawShapeFlyout*>(drawFlyout_.getComponent()))
            flyout->pickAtScreenPoint(screenPoint);
    };
    curve_.onDrawRefused = [this](const juce::String& why) { showStatus(why); };
    curve_.onPenApply = [this] { return applyPenToSelection(); };
    curve_.setDrawBand(adapter_->getDrawRange().lo, adapter_->getDrawRange().hi, adapter_->getDrawRange().cycles);
    restorePen();
    restoreCycleWidth();
    ringButton_.setTriggeredByPopupMenuClicks(true);
    ringButton_.onClick = [this] { openRingMenu(); };
    saveShapeButton_.onClick = [this] { saveSelectedShape(); };
    doneButton_.onClick = [this] {
        if (onDone)
            onDone();
        else
            closeHostingWindow(*this);
    };

    if (adapter_->hasPerNote()) {
        perNote_ = std::make_unique<PerNoteBar>(*adapter_);
        perNote_->setExplicitFocusOrder(order - 1);
        doneButton_.setExplicitFocusOrder(order);
        perNote_->onEdited = [this] { lastGeneration_ = adapter_->getGeneration(); };
        addAndMakeVisible(*perNote_);
    }

    if (libraryKind() == synth::shapes::ShapeKind::Lfo) {
        curve_.setCornersEditable(true);
        buildFormulaRow(order - 1);
        doneButton_.setExplicitFocusOrder(order);
    }

    controller_.onSelect = [this](int) { followSelection(); };
    map_.onCursorSelected = [this](bool) { followSelection(); };
    controller_.onFollowFrame = [this] { shownCurve_->sync(); };
    controller_.onEdit = [this](int index) { setSelected(index); };
    controller_.onChanged = [this] {
        shapes_ = adapter_->getShapes();
        lastGeneration_ = adapter_->getGeneration();
        syncAll();
    };
    map_.onNotice = [this](const juce::String& text) { showStatus(text); };
    map_.dropHooks.accepts = [this](synth::shapes::ShapeKind kind) { return acceptsLibraryShape(kind); };
    map_.dropHooks.hasRoom = [this] { return (int)adapter_->getShapes().size() < adapter_->getMaxShapes(); };
    // A shape dropped on the curve replaces the selected dot's curve, as Pick shape does.
    curve_.dropHooks.accepts = [this](synth::shapes::ShapeKind kind) {
        return selected_ >= 0 && acceptsLibraryShape(kind);
    };
    curve_.dropHooks.targetName = [this] {
        return selected_ >= 0 && selected_ < (int)shapes_.size() ? shapes_[(size_t)selected_].name : juce::String();
    };
    curve_.dropHooks.dropped = [this](const synth::shapes::LibraryShape& shape) {
        stampLibraryShape(selected_, shape);
    };
    map_.dropHooks.dropped = [this](const synth::shapes::LibraryShape& shape, int dot, juce::Point<float> at) {
        dropLibraryShape(shape, dot, at);
    };
    statusLabel_.setJustificationType(juce::Justification::topLeft);
    statusLabel_.setInterceptsMouseClicks(false, false);
    statusLabel_.setAccessible(false); // the message is announced when it appears
    statusLabel_.setAlpha(0.0f);
    addAndMakeVisible(statusLabel_);
    statusFade_.onFrame = [this] { statusLabel_.setAlpha(statusFade_.value()); };
    statusFade_.onSettled = [this] {
        if (!statusFade_.isShown())
            statusLabel_.setText({}, juce::dontSendNotification);
    };
    map_.setEditItemShown(false); // a press already selected the dot; there is no separate edit step here
    map_.showMenu = [this](juce::PopupMenu& menu, juce::Rectangle<int> area) { showMenuNow(menu, area); };
    map_.extendMenu = [this](juce::PopupMenu& menu) {
        juce::Component::SafePointer<ShapeListEditor> safe(this);
        menu.addItem(ShapeMapController::kFourCornersText, [safe] {
            if (safe != nullptr)
                safe->controller_.fourCorners();
        });
    };
    map_.onStripMenu = [this](MorphMap::Axis axis, juce::Rectangle<int> area) {
        if (onStripMenu)
            onStripMenu(axis, area);
    };

    shapes_ = adapter_->getShapes();
    lastGeneration_ = adapter_->getGeneration();
    chipsWatch_ = RestoreWatch(adapter_->restoreSerial());
    setSize(kWidth, perNote_ != nullptr ? kPerNoteHeight : kHeight);
    controller_.refresh();
    setSelected(selected);
    syncAll();
    if (spectrumToggle_ != nullptr) {
        spectrumProbe_ = std::make_unique<SpectrumStateProbe>(*this);
        addAndMakeVisible(*spectrumProbe_);
    }
    startTimerHz(kPollHz);
}

float ShapeListEditor::spectrumPeakDbForTest() const {
    return spectrumDb_.empty() ? FilterSpectrumAnalyser::kMinDb
                               : *std::max_element(spectrumDb_.begin(), spectrumDb_.end());
}

ShapeListEditor::~ShapeListEditor() { stopTimer(); }

int ShapeListEditor::toolbarHeight() const { return pitchRows_ != nullptr ? PitchGridRows::kHeight : kToolbarHeight; }

juce::Component* ShapeListEditor::getChip(int index) const { return chips_->getChip(index); }

juce::Colour ShapeListEditor::getDrawnChipColour(int index) const {
    const auto* chip = chips_->getChip(index);
    return chip != nullptr ? chip->getDrawnColour() : juce::Colour();
}

bool ShapeListEditor::isChipColourGliding(int index) const {
    const auto* chip = chips_->getChip(index);
    return chip != nullptr && chip->isColourGliding();
}

void ShapeListEditor::stepChipColourGlideForTest(double ms) {
    for (int i = 0; chips_->getChip(i) != nullptr; ++i)
        chips_->getChip(i)->stepColourGlideForTest(ms);
}

ShapeDrawRange ShapeListEditor::getDrawRange() const { return adapter_->getDrawRange(); }

void ShapeListEditor::setSelected(int index) {
    finishTyping();
    if (index < 0 && adapter_->hasCursor())
        map_.selectCursor();
    else
        map_.setSelected(juce::jlimit(0, juce::jmax(0, (int)shapes_.size() - 1), index));
    followSelection();
}

/** The map holds the selection; the chips, the curve, its formula and the buttons follow it. */
void ShapeListEditor::followSelection() {
    finishTyping(); // it goes to the shape it was typed on
    selected_ = controller_.shownShape();
    chips_->setSelected(selected_);
    shownCurve_->sync();
    showFormula();
    updateButtonStates();
}

/** True, with the reason on the curve, when the selection is the cursor and so there is no shape to act on. */
bool ShapeListEditor::refuseWithoutShape() {
    if (selected_ >= 0 && selected_ < (int)shapes_.size())
        return false;
    curve_.showReadOnlyHint();
    return true;
}

/** Everything the list drives: the chips, the map and the curve. */
void ShapeListEditor::syncAll() {
    const bool picked = ColourPick::takeSince(chipPickSeen_);
    const bool eased = chipsWatch_.take(adapter_->isRestoring(), adapter_->restoreSerial()) || picked;
    chips_->setShapes(shapes_, eased);
    controller_.refresh();
    if (perNote_ != nullptr)
        perNote_->refresh(shapes_, eased); // its key dots follow the chips
    followSelection();
    resized();
}

void ShapeListEditor::refresh() {
    shapes_ = adapter_->getShapes();
    lastGeneration_ = adapter_->getGeneration();
    syncAll();
}

/** Focus can only move to a component that is on screen, so a window still opening is retried by its owner. */
void ShapeListEditor::focusFirstControl() {
    if (map_.isShowing())
        map_.grabKeyboardFocus();
}

/** Picks up a change made elsewhere (undo, redo, the card's map, a preset load, modulation of the cursor). Our own
   writes update lastGeneration_ as they go, and nothing is reloaded while a curve gesture is open. */
void ShapeListEditor::timerCallback() {
    if (statusClearsAtMs_ != 0 && (juce::int32)(juce::Time::getMillisecondCounter() - statusClearsAtMs_) >= 0) {
        clearStatus();
    }
    pollResponse();
    controller_.pollCursor(); // the map's cursor follows Morph X/Y modulation, at display rate while it moves
    if (map_.is3D() != laidOut3D_ || map_.getShownDirections() != laidOutDirections_)
        resized(); // the map's height follows its margins
    if (pitchRows_ != nullptr)
        pitchRows_->poll();
    shownCurve_->sync();
    if (shownCurve_->isGestureOpen() || adapter_->getGeneration() == lastGeneration_)
        return;
    refresh();
}

/** A refused key says why under the map, and to a screen reader, instead of doing nothing; a done note (refused
    false) reads in the muted text colour so it does not look like an error. */
void ShapeListEditor::showStatus(const juce::String& text, bool refused) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    statusLabel_.setColour(juce::Label::textColourId, refused ? colors.error : colors.textMuted);
    statusLabel_.setText(text, juce::dontSendNotification);
    statusFade_.setShown(true);
    statusLabel_.setAlpha(statusFade_.value());
    statusClearsAtMs_ = juce::Time::getMillisecondCounter() + kStatusShowMs;
    juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

// The words stay (and keep their colour) while the line fades out; a clear that lands at once has nothing left to fade.
void ShapeListEditor::clearStatus() {
    statusClearsAtMs_ = 0;
    statusFade_.setShown(false);
    statusLabel_.setAlpha(statusFade_.value());
    if (!statusFade_.isFading())
        statusLabel_.setText({}, juce::dontSendNotification);
}

/** The buttons that act on one shape grey while the curve shows the blend, and say what to do. */
void ShapeListEditor::updateButtonStates() {
    const bool several = (int)shapes_.size() > 1;
    const bool room = (int)shapes_.size() < adapter_->getMaxShapes();
    const bool shape = selected_ >= 0;
    const auto set = [shape](juce::TextButton& button, bool usable, const juce::String& explanation) {
        button.setEnabled(shape && usable);
        styleButton(button, shape ? explanation : juce::String(kPickADotFirst));
    };
    addButton_.setEnabled(room);
    set(duplicateButton_, room, "A copy of the selected shape");
    set(deleteButton_, several, "Remove the selected shape (one always stays)");
    set(renameButton_, true, "Name the selected shape");
    set(pickShapeButton_, true, actiontext::kPickShapeTip); // the card's Pick shape: one action, one text
    set(saveShapeButton_, true, "Keep the selected shape's curve under a name, in the Sounds tab's Shapes");
    set(ringButton_, true, "Place dots at a note's harmonic ratios so the filter rings at those pitches");
}

/** One button press as one undo step: the mutation runs between beginEdit and endEdit. */
void ShapeListEditor::edit(const std::function<void(std::vector<ShapeItem>&)>& mutate) {
    finishTyping();
    adapter_->beginEdit();
    mutate(shapes_);
    adapter_->setShapes(shapes_);
    adapter_->endEdit();
    shapes_ = adapter_->getShapes();
    lastGeneration_ = adapter_->getGeneration();
    syncAll();
}

void ShapeListEditor::showMenuNow(juce::PopupMenu& menu, juce::Component& target) {
    if (showMenu)
        showMenu(menu);
    else
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target));
}

/** The map's dot menu: opens beside the dot. A test sees the menu through `showMenu` and the area through
    `showMenuAtArea`. */
void ShapeListEditor::showMenuNow(juce::PopupMenu& menu, juce::Rectangle<int> screenArea) {
    if (showMenuAtArea)
        showMenuAtArea(menu, screenArea);
    else if (showMenu)
        showMenu(menu);
    else
        menu.showMenuAsync(
            contextMenuOptions(map_.menuOpenedFromKeyboard() ? std::optional(screenArea) : std::nullopt));
}

void ShapeListEditor::refreshCurveTooltip() {
    curve_.setTooltip(withPointZoomKeys("Shape curve: double-click adds, " + moveChordLabel() + " move a point (" +
                                            fineChordLabel() + ": finely)",
                                        snapKey_.getShortcuts()));
}

void ShapeListEditor::refreshSnapTooltips() {
    refreshCurveTooltip();
    if (pitchRows_ != nullptr)
        pitchRows_->refreshSnapTooltips(snapKey_);
}

/** The Snap key: flips the Filter shape editor's Snap buttons and says what it did, or why nothing can snap. A window
    with no Snap buttons leaves the key to the app. */
bool ShapeListEditor::flipSnapFromKey() {
    if (pitchRows_ == nullptr)
        return false;
    bool refused = false;
    const auto text = pitchRows_->flipSnaps(refused);
    showStatus(text, refused);
    return true;
}

bool ShapeListEditor::keyPressed(const juce::KeyPress& key) {
    if (snapKey_.matches(key) && flipSnapFromKey())
        return true;
    if (pickToolFromKey(key) || curve_.zoomKeyPressed(key, snapKey_.getShortcuts()))
        return true;
    if (curve_.hasCorners() && curve_.hasKeyboardFocus(true) && isMenuKeyFrom(toolKeys_.getAnchor(), key))
        return curve_.showPointMenuForKeyboard();
    if (key != juce::KeyPress::escapeKey)
        return onAppShortcut && onAppShortcut(key);
    if (onDone)
        onDone();
    else
        closeHostingWindow(*this);
    return true;
}

void ShapeListEditor::lookAndFeelChanged() {
    applyDestructiveLook(deleteButton_);
    // The window behind the content is backed with the same opaque colour, so a theme switch keeps both in step.
    if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
        window->setBackgroundColour(synth::theme::windowBackgroundFor(synth::theme::themeOf(*this)));
    repaint();
}

void ShapeListEditor::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    g.fillAll(synth::theme::windowBackgroundFor(theme)); // opaque: Neon's surface is translucent
    if (!gridLabelArea_.isEmpty()) {
        g.setColour(colors.textMuted);
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        g.drawText("Grid", gridLabelArea_, juce::Justification::centredLeft, false);
    }
}

void ShapeListEditor::resized() {
    auto area = getLocalBounds().reduced(kMargin);
    auto bottom = area.removeFromBottom(bottomBarHeight());
    area.removeFromBottom(kGap);
    doneButton_.setBounds(
        bottom.removeFromRight(96).removeFromTop(PerNoteBar::kRowHeight).withSizeKeepingCentre(96, kButtonHeight));
    bottom.removeFromRight(kGap);
    if (perNote_ != nullptr)
        perNote_->setBounds(bottom);
    if (formula_ != nullptr) // under the curve, as wide as what is left of Done
        formula_->setBounds(bottom.withTrimmedLeft(kMapSize + kMargin));

    auto left = area.removeFromLeft(kMapSize);
    laidOut3D_ = map_.is3D();
    laidOutDirections_ = map_.getShownDirections();
    int extraBars = 0;
    for (unsigned bits = laidOutDirections_; bits != 0; bits >>= 1)
        extraBars += (int)(bits & 1u);
    const int mapHeight = MorphMap::squareHeightFor(kMapSize, laidOut3D_, extraBars); // the plot stays square
    map_.setBounds(left.removeFromTop(juce::jmin(left.getHeight(), mapHeight)));
    statusLabel_.setBounds(left.removeFromTop(kStatusHeight).withTrimmedTop(kGap));
    area.removeFromLeft(kMargin);

    chips_->setBounds(area.removeFromTop(chips_->getRequiredHeight(area.getWidth())));
    area.removeFromTop(kGap);
    if (hasToolbar()) {
        layoutToolbar(area.removeFromTop(toolbarHeight()));
        area.removeFromTop(kGap);
    }

    auto buttons = area.removeFromBottom(kButtonHeight);
    area.removeFromBottom(kGap);
    curve_.setBounds(area);
    zoomBar_.placeUnder(area);

    // Delete is the destructive action: alone at the right end of the row, apart from the others. The other buttons are
    // as wide as their words (the tool button as its longest tool name and icon) plus an equal padding, the most
    // padding that lets the row fit; with Ring helpers the row holds one more button, so the padding and the gaps are
    // smaller.
    const bool ring = pitchRows_ != nullptr;
    deleteButton_.setBounds(buttons.removeFromRight(ring ? 56 : 64));
    juce::TextButton* order[] = {&addButton_,  &duplicateButton_, &renameButton_,   &pickShapeButton_,
                                 &drawButton_, &ringButton_,      &saveShapeButton_};
    const int gap = ring ? kGap / 2 : kGap;
    std::vector<juce::TextButton*> shown;
    std::vector<float> content;
    for (auto* button : order) {
        if (!ring && button == &ringButton_)
            continue;
        const auto font = button->getLookAndFeel().getTextButtonFont(*button, kButtonHeight);
        float width = juce::GlyphArrangement::getStringWidth(font, button->getButtonText());
        if (button == &drawButton_)
            width = drawButton_.widestContentWidth(); // one width for every tool, so the row never moves
        shown.push_back(button);
        content.push_back(width);
    }
    float contentTotal = 0.0f;
    for (const float w : content)
        contentTotal += w;
    // One pixel per button is kept back for rounding each width up, so no word is clipped by a fraction of a pixel.
    const float room = (float)buttons.getWidth() - (float)((gap + 1) * (int)shown.size());
    const float pad = juce::jlimit(kMinButtonPad, kMaxButtonPad, (room - contentTotal) / (2.0f * (float)shown.size()));
    for (size_t i = 0; i < shown.size(); ++i) {
        shown[i]->setBounds(buttons.removeFromLeft((int)std::ceil(content[i] + 2.0f * pad)));
        buttons.removeFromLeft(gap);
    }
}

} // namespace synth::ui
