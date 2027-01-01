#include "ModCurveWindow.h"

#include "ModCurveChip.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPalette.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/OpenedFrom.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveGridNoteLength.h"
#include "UI/ModuleViews/ModReadout/ModReadoutTrigger.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kWindowPad = 12;
constexpr int kChipSide = kCardChipComponentSide;
constexpr int kWindowRowH = 26;
// The bottom row is as tall as its Snap chip needs (the 24 px chip plus its focus ring room); the other controls stay
// kWindowRowH tall, centred in it. The hint sits 2 px above it (6 less the 4 px the centred controls stand in).
constexpr int kBottomRowH = 24 + kChipRingPad;
constexpr int kHintGap = 2;
constexpr int kHintH = 32;
constexpr int kZoomBarRoom = PointZoomBar::kHeight + 1;
constexpr int kGridLabelW = 34;
constexpr int kGridW = 70;
constexpr int kBottomGap = 8;
constexpr int kChipGap = 6;
constexpr int kLabelGap = 6; // the design system's space unit, a caption to its control
constexpr float kInStartScale = 0.82f;
constexpr float kOutEndScale = 0.9f;
constexpr double kInMs = 220.0;
constexpr double kOutMs = 150.0;

popup_motion::Style motionStyle(juce::Component::SafePointer<juce::Component> anchor,
                                juce::Component::SafePointer<juce::DialogWindow> window) {
    popup_motion::Style style;
    style.inSlidePx = 0.0f;
    style.outSlidePx = 0.0f;
    style.overshoot = true;
    style.inMs = kInMs;
    style.outMs = kOutMs;
    style.alphaInFraction = 0.6f;
    style.inStartScale = kInStartScale;
    style.outEndScale = kOutEndScale;
    const auto centre = [anchor, window]() -> juce::Point<int> {
        if (anchor != nullptr)
            return anchor->localAreaToGlobal(anchor->getLocalBounds()).getCentre();
        return window != nullptr ? window->getScreenBounds().getCentre() : juce::Point<int>();
    };
    style.anchor = centre;
    style.body = [window]() -> juce::Component* { return window != nullptr ? window->getContentComponent() : nullptr; };
    style.bodyPivot = [centre, window]() -> juce::Point<float> {
        if (window == nullptr)
            return {};
        return (centre() - window->getContentComponent()->getScreenPosition()).toFloat();
    };
    return style;
}
} // namespace

juce::String ModCurveWindowContent::hintText() {
    return "Double-click to add a point; double-click a point to remove it. Drag a point to move it, or right-click it "
           "for more. Drag the ring on a sloping segment to bend it. Snap rounds points to the grid; hold Shift to "
           "place them freely.";
}

int ModCurveWindowContent::gridDivisions(const juce::String& itemText) {
    return itemText.fromLastOccurrenceOf("/", false, false).getIntValue(); // "1/8" and an old "Grid 1/8" alike
}

ModCurveWindowContent::ModCurveWindowContent(std::shared_ptr<ModCurveEditTarget> target)
    : target_(std::move(target))
    , view_(target_)
    , builtIns_(ModCurvePresetStore::builtIns()) {
    setTitle(target_->title());
    setComponentID("modCurveWindow");
    addAndMakeVisible(view_);
    view_.editor().setComponentID("modCurveWindowEditor");
    view_.editor().setZoomEnabled(true);
    zoomBar_.attachTo(*view_.editor().getZoomView());
    addAndMakeVisible(zoomBar_);
    for (const auto& entry : builtIns_) {
        auto chip = std::make_unique<ModCurvePresetButton>(entry.name);
        chip->setTitle(entry.name + " curve");
        chip->setTooltip("Use the " + entry.name + " curve");
        chip->onClick = [this, entry] { useCurve(entry.curve); };
        addAndMakeVisible(*chip);
        chips_.push_back(std::move(chip));
    }
    resetButton_.setTitle("Reset curve");
    resetButton_.setTooltip("Back to the straight line and the full range");
    resetButton_.onClick = [this] { useCurve(synth::ModCurve::linear()); };
    doneButton_.setTitle("Done");
    doneButton_.setTooltip(synth::ui::actiontext::kDoneCloseWindowTip);
    doneButton_.onClick = [this] { close(); };
    snapButton_.setComponentID("modCurveSnap");
    snapButton_.setLayout(ToolbarButtonLayout::Inline);
    snapButton_.setLabel("Snap", true);
    snapButton_.setClickingTogglesState(true);
    snapButton_.setWantsKeyboardFocus(true);
    refreshSnapTooltip();
    snapButton_.onClick = [this] { applyGrid(); };
    snapModeButton_.onModeChanged = [this](SnapMode) { applyGrid(); };
    gridLabel_.setText("Grid", juce::dontSendNotification);
    gridLabel_.setFont(juce::Font(juce::FontOptions(12.0f)));
    gridLabel_.setJustificationType(juce::Justification::centredRight);
    gridLabel_.setInterceptsMouseClicks(false, false);
    gridLabel_.setAccessible(false); // the box carries its own name
    gridLabel_.setWantsKeyboardFocus(false);
    gridBox_.setComponentID("modCurveGrid");
    gridBox_.setTitle("Curve grid");
    gridBox_.setTooltip("Grid: how many cells the input and output range are cut into, for the grid lines and Snap");
    gridBox_.setChoices({"1/2", "1/4", "1/8", "1/16", "1/32"});
    gridBox_.setKindUnavailableTip(synth::NoteKind::triplet, "No triplet grid: the cells are straight divisions");
    gridBox_.setKindUnavailableTip(synth::NoteKind::dotted, "No dotted grid: the cells are straight divisions");
    gridBox_.setCurrentName("1/8", juce::dontSendNotification);
    gridBox_.onChange = [this] { applyGrid(); };
    addAndMakeVisible(resetButton_);
    addAndMakeVisible(doneButton_);
    addAndMakeVisible(snapButton_);
    addAndMakeVisible(snapModeButton_);
    lookAndFeelChanged();
    addAndMakeVisible(gridLabel_);
    addAndMakeVisible(gridBox_);
    applyGrid();
    view_.onTargetGone = [this] { close(); };
    changeHandle_ = target_->watchChanges([this] { syncChips(); });
    restoreHandle_ = target_->watchRestore([this] { syncChips(); });
    syncChips();
    if (auto* canvas = target_->editor(); canvas != nullptr && !target_->isMacroKnob()) {
        readoutButton_ = std::make_unique<ModReadoutTrigger>(*canvas, "Show What This Cable Moves");
        readoutButton_->query = [cable = target_->attenuverterId()] { return ModReadoutQuery{{}, cable}; };
        readoutButton_->keepOpenAt = [this](juce::Point<int> point) {
            return view_.editor().getScreenBounds().contains(point);
        };
        // Beside the window on either side, not over it: the panel's arrow starts at the window's edge.
        readoutButton_->anchorArea = [this] {
            const auto button = readoutButton_->getScreenBounds();
            return button.withX(getScreenBounds().getX()).withWidth(getScreenBounds().getWidth());
        };
        readoutButton_->onAppShortcut = [this](const juce::KeyPress& key) {
            return onAppShortcut && onAppShortcut(key);
        };
        addAndMakeVisible(*readoutButton_);
        readoutButton_->syncAvailability();
    }
    for (auto* fade : {&messageFade_, &swapFade_})
        fade->repaintArea = [this] { return hintArea(); };
    swapFade_.snapTo(true);
    setSize(580, 452); // 12 more than 440: the chip row below it grew by 9, its gap shrank by 4, the zoom bar took 7
}

// Another curve took the place of the one that was zoomed, so the whole of it shows.
void ModCurveWindowContent::useCurve(const synth::ModCurve& curve) {
    target_->setOnce(curve);
    view_.editor().fitView();
}

ModCurveWindowContent::~ModCurveWindowContent() = default;

void ModCurveWindowContent::refreshSnapTooltip() {
    view_.editor().setTooltip(withPointZoomKeys("Curve editor: double-click adds, " + moveChordLabel() +
                                                    " move a point (" + fineChordLabel() + ": finely)",
                                                snapKey_.getShortcuts()));
    snapButton_.setTooltip(
        snapKey_.tooltip(SnapToggleButton::tooltipLead() + ": points land on the grid lines (Shift places freely)"));
    snapModeButton_.setTooltipDecorator([this](const juce::String& text) { return snapKey_.tooltip(text); });
}

void ModCurveWindowContent::setApplicationProperties(juce::ApplicationProperties* props) {
    snapModeButton_.setApplicationProperties(props); // announces the restored mode, which re-applies the grid
}

// The hint cross-fades into the message and back. A message that replaces one still showing (or still fading out)
// cross-fades from it too, so the line is never empty and never pops.
void ModCurveWindowContent::flipSnapFromKey() {
    snapButton_.setToggleState(!snapButton_.getToggleState(), juce::dontSendNotification);
    applyGrid();
    const auto text = WindowSnapKey::message(snapButton_.getToggleState());
    if (messageFade_.value() > 0.0f && text != snapMessage_) {
        previousMessage_ = snapMessage_;
        snapMessage_ = text;
        swapFade_.snapTo(false);
        swapFade_.setShown(true);
    } else {
        previousMessage_.clear();
        snapMessage_ = text;
        swapFade_.snapTo(true);
    }
    messagePending_ = true;
    messageFade_.setShown(true);
    repaint(hintArea());
    // Only the latest press clears the message, so a quick second press keeps its own full 1.8 s.
    juce::Timer::callAfterDelay(
        1800, [safe = juce::Component::SafePointer<ModCurveWindowContent>(this), serial = ++snapMessageSerial_] {
            if (safe != nullptr && safe->snapMessageSerial_ == serial)
                safe->endSnapMessage();
        });
}

// The message's words stay in snapMessage_ so they are still drawn while they fade out.
void ModCurveWindowContent::endSnapMessage() {
    messagePending_ = false;
    messageFade_.setShown(false);
}

void ModCurveWindowContent::applyGrid() {
    auto& editor = view_.editor();
    auto grid = curvegrid::gridForDivisions(gridDivisions(gridBox_.getCurrentName()));
    grid.snapX = snapsTime(snapModeButton_.getMode());
    grid.snapY = snapsLevel(snapModeButton_.getMode());
    editor.setGrid(grid);
    editor.setSnapToGrid(snapButton_.getToggleState());
}

void ModCurveWindowContent::syncChips() {
    const auto curve = target_->read();
    if (!curve)
        return;
    for (size_t i = 0; i < chips_.size(); ++i)
        chips_[i]->setToggleState(builtIns_[i].curve == *curve, juce::dontSendNotification);
}

void ModCurveWindowContent::close() {
    if (onClose)
        onClose();
    else
        closeHostingWindow(*this);
}

void ModCurveWindowContent::focusFirstControl() { chips_.front()->grabKeyboardFocus(); }

juce::Rectangle<int> ModCurveWindowContent::hintArea() const {
    return {kWindowPad, getHeight() - kWindowPad - kBottomRowH - kHintGap - kHintH, getWidth() - 2 * kWindowPad,
            kHintH};
}

ModCurveWindowContent::HintAlphas ModCurveWindowContent::hintAlphas() const {
    const float message = messageFade_.value();
    const float newest = swapFade_.value();
    return {1.0f - message, message * newest, message * (1.0f - newest)};
}

void ModCurveWindowContent::drawHintText(juce::Graphics& g, const juce::String& text, float alpha) const {
    if (alpha <= 0.0f || text.isEmpty())
        return;
    const auto p = modDotPaletteFor(*this);
    g.setColour(p.muted.withMultipliedAlpha(alpha));
    g.setFont(p.mono(12.0f));
    g.drawFittedText(text, hintArea(), juce::Justification::centredLeft, 2);
}

void ModCurveWindowContent::paint(juce::Graphics& g) {
    g.fillAll(modDotPaletteFor(*this).panel);
    const auto alphas = hintAlphas();
    drawHintText(g, hintText(), alphas.hint);
    drawHintText(g, snapMessage_, alphas.message);
    drawHintText(g, previousMessage_, alphas.previous);
}

void ModCurveWindowContent::lookAndFeelChanged() {
    gridLabel_.setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
}

void ModCurveWindowContent::resized() {
    auto area = getLocalBounds().reduced(kWindowPad);
    const auto bottomRow = area.removeFromBottom(kBottomRowH);
    auto bottom = bottomRow.withSizeKeepingCentre(bottomRow.getWidth(), kWindowRowH);
    area.removeFromBottom(kHintGap + kHintH + kZoomBarRoom);
    auto top = area.removeFromTop(kWindowRowH);
    area.removeFromTop(8);
    view_.setBounds(area);
    zoomBar_.placeUnder(area);
    const int chipW = 80;
    for (size_t i = 0; i < chips_.size(); ++i) {
        chips_[i]->setBounds(top.removeFromLeft(chipW));
        top.removeFromLeft(kChipGap);
    }
    doneButton_.setBounds(bottom.removeFromRight(90));
    bottom.removeFromRight(8);
    resetButton_.setBounds(bottom.removeFromRight(90));
    if (readoutButton_ != nullptr) {
        bottom.removeFromRight(8);
        readoutButton_->setBounds(bottom.removeFromRight(kChipSide)); // on the row's own line, so Tab reads it there
    }
    // The two chips paint their 24 px in the middle of the whole bottom row.
    snapButton_.setBounds(
        bottom.removeFromLeft(snapButton_.getPreferredWidth()).withY(bottomRow.getY()).withHeight(kBottomRowH));
    bottom.removeFromLeft(kBottomGap / 2);
    snapModeButton_.setBounds(
        bottom.removeFromLeft(snapModeButton_.getFixedWidth()).withY(bottomRow.getY()).withHeight(kBottomRowH));
    bottom.removeFromLeft(kBottomGap * 2);
    gridLabel_.setBounds(bottom.removeFromLeft(kGridLabelW));
    bottom.removeFromLeft(kLabelGap);
    gridBox_.setBounds(bottom.removeFromLeft(kGridW));
}

bool ModCurveWindowContent::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        if (readoutButton_ != nullptr && readoutButton_->isOpen()) {
            readoutButton_->close(); // the panel first, the window on the next Escape
            return true;
        }
        close();
        return true;
    }
    if (snapKey_.matches(key)) {
        flipSnapFromKey();
        return true;
    }
    if (view_.editor().zoomKeyPressed(key, snapKey_.getShortcuts()))
        return true;
    return onAppShortcut && onAppShortcut(key);
}

namespace test_hooks {
std::function<void(std::unique_ptr<ModCurveWindowContent>)>& modCurveWindowHookForTest() {
    static std::function<void(std::unique_ptr<ModCurveWindowContent>)> hook;
    return hook;
}
} // namespace test_hooks

juce::DialogWindow* openModCurveWindow(std::shared_ptr<ModCurveEditTarget> target, juce::Component* anchor,
                                       juce::Component* openedBy) {
    auto content = std::make_unique<ModCurveWindowContent>(std::move(target));
    setOpenedFrom(*content, openedBy);
    if (auto& hook = test_hooks::modCurveWindowHookForTest()) {
        hook(std::move(content));
        return nullptr;
    }
    content->onAppShortcut = makeAppShortcutRelay(anchor);
    if (auto* canvas = dynamic_cast<GraphEditor*>(anchor))
        content->setApplicationProperties(canvas->getModDot().host.appProperties);
    content->snapKey().setAnchor(anchor);
    content->refreshSnapTooltip();
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = content->windowTitle();
    options.content.setOwned(content.release());
    options.componentToCentreAround = anchor != nullptr ? anchor->getTopLevelComponent() : nullptr;
    options.useNativeTitleBar = true;
    options.resizable = true;
    auto* dialog = PopupMotion::launchDialog(
        options, [anchor](juce::DialogWindow& window) { return motionStyle(anchor, &window); });
    if (dialog == nullptr)
        return nullptr;
    dialog->setResizeLimits(ModCurveWindowContent::kMinWidth, ModCurveWindowContent::kMinHeight, 4000, 4000);
    juce::MessageManager::callAsync([window = juce::Component::SafePointer<juce::DialogWindow>(dialog)] {
        if (window == nullptr)
            return;
        window->toFront(true);
        if (auto* content = dynamic_cast<ModCurveWindowContent*>(window->getContentComponent()))
            content->focusFirstControl();
    });
    return dialog;
}

} // namespace synth::ui
