// Concern: the modulator row's construction, names, layout and paint. The edits, the live-value refresh and
// the menu live in ModulatorRowEdits.cpp; the band in the lanes region is ModulatorBand.
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"

#include "Modules/LfoRateDivisions.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/CardBody/CardBodySwapMotion.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorAmountLane.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackColour.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kPadding = 4;
constexpr int kShapeIconWidth = 22;
constexpr int kSyncWidth = 48;
constexpr int kGap = 2;
constexpr int kAmountTextWidth = 34; // "-100%"
constexpr int kRateTextWidth = 42;   // "20.0 Hz"
constexpr int kMarkerGap = 2;        // between the marker and the name button, whose own padding makes the rest
constexpr int kNameButtonHeight = 20;
constexpr float kValueFontSize = 9.0f;
constexpr int kMinNameWidth = 40; // px of the title kept for the name when the chips want more

struct RowColours {
    juce::Colour surface;
    juce::Colour border;
    juce::Colour text;
    juce::Colour textMuted;
};

RowColours coloursFor(const juce::Component& c) {
    const auto& t = synth::theme::themeOf(c).colors;
    return {t.surface, t.border, t.textPrimary, t.textMuted};
}

// A small control's value, drawn beside its bar: the slider shows no text box of its own, because a
// text box is an extra editable child with no name of its own for a screen reader, and not over the bar,
// whose fader cap would cover it.
void paintSliderValue(juce::Graphics& g, juce::Slider& slider, juce::Rectangle<int> area, juce::Colour colour) {
    if (!slider.isVisible() || area.isEmpty())
        return;
    g.setColour(colour);
    g.setFont(juce::Font(juce::FontOptions(kValueFontSize)));
    g.drawText(slider.getTextFromValue(slider.getValue()), area, juce::Justification::centredRight, false);
}
} // namespace

// The row's test-mode state lives on this 1x1 child so ModulatorRow.h need not include TestModeStateSource.h (a
// scenario reads "<row title> > modulatorRowState").
class ModulatorRowStateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit ModulatorRowStateProbe(std::function<void(juce::DynamicObject&)> fill)
        : fill_(std::move(fill)) {
        setComponentID("modulatorRowState");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override { fill_(into); }

private:
    std::function<void(juce::DynamicObject&)> fill_;
};

ModulatorRow::ModulatorRow(const ModulatorInfo& info, TrackHeaderHost* host, const juce::String& parameterName,
                           LaneControlSet* controls)
    : info_(info)
    , host_(host)
    , parameterName_(parameterName)
    , strip_(LaneControlKind::Mod, controls, controlActions()) {
    colourGlide_ = std::make_unique<RestoredColourGlide>(*this);
    rateHz_ = std::make_unique<synth::ui::FineDragSlider>();
    setComponentID("modulatorRow");
    // The row is a keyboard stop of its own, like a lane header (Up/Down walk the track list through it). A press does
    // not grab focus (it may become a drag); a plain click on the row, not on a control, takes it on release.
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    addAndMakeVisible(marker_);
    marker_.addMouseListener(this, false);
    addAndMakeVisible(nameButton_);
    addChildComponent(outsideMark_);
    outsideMark_.addMouseListener(this, false);
    nameButton_.onClick = [this] { openChangeSourcePicker(); };
    addAndMakeVisible(strip_);
    strip_.onPreferredWidthChanged = [this] { resized(); };
    nameButton_.onPreferredWidthChanged = [this] { resized(); };
    strip_.onEditLookChanged = [this] { repaint(); };
    strip_.onContextMenu = [this](juce::Point<int> screen) { showMenuAt(contextMenuOptionsAtPoint(screen)); };
    if (info_.isLfo)
        initLfoControls();
    // The arrow is a Tab stop and toggles on Return/Space or a click; a right-click on it is the row's menu.
    addAndMakeVisible(foldArrow_);
    foldArrow_.onClick = [this] {
        if (onFoldRequested)
            onFoldRequested(!collapsed_);
    };
    foldArrow_.onPopupMenuRequested = [this] { showMenuAt(contextMenuOptionsAtPointer()); };
    stateProbe_ =
        std::make_unique<ModulatorRowStateProbe>([this](juce::DynamicObject& into) { addTestModeState(into); });
    addAndMakeVisible(*stateProbe_);
    stateProbe_->setBounds(0, 0, 1, 1);
    applyNames();
    refreshValues();
}

ModulatorRow::~ModulatorRow() = default;

// Tab reaches every control; a click does not move focus off the clips, whose Cmd+X/C/V the app
// routes by where real focus sits (same rule as the lane header).
void ModulatorRow::initLfoControls() {
    if (lfoControlsBuilt_)
        return;
    lfoControlsBuilt_ = true;
    const juce::StringArray shapes{"Sine", "Triangle", "Sawtooth", "Square", "S&H", "Custom"};
    for (int i = 0; i < shapes.size(); ++i)
        shape_.addItem(shapes[i], i + 1);
    syncRate_.setChoices(synth::lfoRateDivisions());

    rateHz_->setSliderStyle(juce::Slider::LinearBar);
    rateHz_->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    rateHz_->setNormalisableRange(juce::NormalisableRange<double>(0.01, 20.0, 0.01, 0.5));
    rateHz_->textFromValueFunction = [](double v) { return juce::String(v, v < 10.0 ? 2 : 1) + " Hz"; };
    sync_.setButtonText("Sync");

    for (juce::Component* c : std::initializer_list<juce::Component*>{&shape_, &syncRate_, rateHz_.get(), &sync_}) {
        c->setMouseClickGrabsKeyboardFocus(false);
        c->setWantsKeyboardFocus(true);
        c->addKeyListener(this);
        addChildComponent(c);
    }
    shape_.setVisible(true);
    sync_.setVisible(true);

    // Every edit names the LFO the row shows at the time: setRouting may re-bind the row to another one.
    shape_.onChange = [this] {
        shapeIcon_.setShape(shape_.getSelectedId() - 1);
        edit(info_.sourceUuid, "shape", (float)(shape_.getSelectedId() - 1), ParameterEditPhase::Once);
    };
    syncRate_.onChange = [this] {
        edit(info_.sourceUuid, "rateSync", (float)(syncRate_.getSelectedId() - 1), ParameterEditPhase::Once);
    };
    sync_.onClick = [this] {
        edit(info_.sourceUuid, "mode", sync_.getToggleState() ? 1.0f : 0.0f, ParameterEditPhase::Once);
        refreshValues(); // swaps the sync-rate combo and the Hz bar
    };
    wireDragEdits(*rateHz_, "rateHz", [](double v) { return (float)v; });

    // The picture is display only; a right-click on it reaches the row's menu through the row's mouse listener.
    addAndMakeVisible(shapeIcon_);
    shapeIcon_.addMouseListener(this, false);
}

// Display only, like the marker: a press or a right-click on it reaches the row through the row's mouse listener.
ModulatorOutsideMark::ModulatorOutsideMark() {
    setComponentID("modulatorOutsideMark");
    setAccessible(false); // the row's own name says where the source lives
    setInterceptsMouseClicks(true, false);
}

void ModulatorOutsideMark::paint(juce::Graphics& g) {
    synth::theme::paintGlyph(g, synth::theme::Glyph::Detach, getLocalBounds().toFloat(),
                             synth::theme::themeOf(*this).colors.textMuted);
}

void ModulatorRow::setInfo(const ModulatorInfo& info, const juce::String& parameterName) {
    jassert(info.key() == info_.key());
    info_ = info;
    parameterName_ = parameterName;
    applyNames();
    resized(); // the name button is as wide as the name: a title that changed under the same key needs its width
    repaint();
}

// A routing replaced in place (Change source, Change parameter, the undo of either) keeps its row, so focus, the fold
// and the slot stay; only what names or drives the source changes. When the source itself changed, the parts that show
// it (the name, the shape picture, the LFO controls) are pictured first, then the row re-binds and re-lays out at once,
// and the pictures shrink away before the new parts grow in: animation.md "Controls swapping in place". It lands at
// once off screen, under Reduce Motion or with Animations off.
void ModulatorRow::setRouting(const ModulatorInfo& info, const juce::String& parameterName) {
    if (info.key() == info_.key()) {
        setInfo(info, parameterName);
        return;
    }
    finishSwapMotion();
    // Only a changed source swaps its name and controls; a new Attenuverter or target under the same source (Change
    // parameter, Duplicate, their undo) re-binds with nothing moving.
    const bool sourceChanged = info.sourceUuid != info_.sourceUuid || info.sourceChannel != info_.sourceChannel ||
                               info.isLfo != info_.isLfo || info.isEnvelope != info_.isEnvelope;
    const bool animate = sourceChanged && canAnimateSwap() && !getLocalBounds().isEmpty();
    std::vector<synth::SwapMotion::Departure> leaving;
    if (animate)
        for (auto* part : sourceParts())
            if (part->isVisible() && !part->getBounds().isEmpty())
                leaving.push_back({createComponentSnapshot(part->getBounds(), true, 2.0f), part->getBounds()});
    info_ = info;
    parameterName_ = parameterName;
    if (info_.isLfo)
        initLfoControls();
    applySourceKind();
    applyNames();
    refreshValues();
    resized();
    repaint();
    if (!animate)
        return;
    std::vector<synth::SwapMotion::Arrival> arriving;
    for (auto* part : sourceParts())
        if (part->isVisible() && !part->getBounds().isEmpty())
            arriving.push_back({part, nullptr, part->getBounds()});
    swap_ = std::make_unique<synth::SwapMotion>(*this, std::move(leaving), std::move(arriving));
    ++swapsStarted_;
    auto landed = [this] {
        applySourceKind(); // a fold or a mode flip during the motion decides what shows now
        refreshValues();
    };
    // A forced test swap runs on the test's clock: real frames would land it during a slow runner's message loop.
    if (forceSwapForTest_)
        swap_->holdForTest(std::move(landed));
    else
        swap_->run(std::move(landed));
}

// The LFO controls and the shape picture show for an LFO source only, and not on a folded row (refreshValues picks the
// sync-rate combo or the Hz bar).
void ModulatorRow::applySourceKind() {
    if (!lfoControlsBuilt_)
        return;
    const bool show = info_.isLfo && !isCompactLook();
    const bool wasShown = shape_.isVisible();
    setPartVisible(shape_, show);
    setPartVisible(sync_, show);
    setPartVisible(shapeIcon_, show);
    if (!info_.isLfo) {
        setPartVisible(syncRate_, false);
        setPartVisible(*rateHz_, false);
    }
    if (show && !wasShown)
        applyCrowdAlpha();
}

// A part a running swap holds hidden (the leaving pictures are still shrinking) stays hidden; the swap shows it.
void ModulatorRow::setPartVisible(juce::Component& part, bool visible) {
    if (swap_ != nullptr && swap_->holdsHidden(part))
        return;
    part.setVisible(visible);
}

std::vector<juce::Component*> ModulatorRow::sourceParts() {
    std::vector<juce::Component*> parts{&nameButton_};
    if (lfoControlsBuilt_)
        parts.insert(parts.end(), {&shapeIcon_, &shape_, &syncRate_, rateHz_.get(), &sync_});
    return parts;
}

bool ModulatorRow::canAnimateSwap() const {
    return (forceSwapForTest_ || isShowing()) && !prefersReducedMotion() && !animationsOff();
}

void ModulatorRow::finishSwapMotion() {
    if (swap_ != nullptr)
        swap_->finish();
}

bool ModulatorRow::isSwapMotionRunning() const { return swap_ != nullptr && swap_->isRunning(); }

void ModulatorRow::stepSwapMotionForTest(double elapsedMs) {
    if (swap_ != nullptr)
        swap_->setElapsed(elapsedMs);
}

// Every name says which parameter and which source it controls, so a screen reader moving through a
// stack of rows ("Cutoff LFO shape", "Cutoff LFO rate") never has to guess. The amount is not a control
// here: it is the band's ("Cutoff LFO 1 amount").
void ModulatorRow::applyNames() {
    const auto who = parameterName_ + " " + (info_.isLfo ? juce::String("LFO") : info_.sourceTitle);
    const auto name = [](juce::Component& c, const juce::String& text) {
        c.setTitle(text);
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(&c))
            tip->setTooltip(text);
    };
    const auto place = info_.sourcePlace.isNotEmpty() ? ", from " + info_.sourcePlace : juce::String();
    setTitle(info_.sourceTitle + " mod lane on " + parameterName_ + place);
    outsideMark_.setVisible(info_.sourcePlace.isNotEmpty());
    outsideMark_.setTooltip(info_.sourceTitle + " lives in " + info_.sourcePlace + ", outside this macro");
    setTooltip("Right-click, Shift+F10 or Return for the " + who +
               " modulator menu. Drag to reorder or move to another lane");
    const auto kind = info_.isLfo ? juce::String("an LFO") : info_.isEnvelope ? "an envelope" : "a modulator";
    marker_.setTooltip("Mod lane: " + kind + " moves this parameter");
    nameButton_.setName(info_.sourceTitle);
    const bool canChange = host_ != nullptr && host_->canChangeModulatorSource(info_);
    nameButton_.setActionText("Change source of " + info_.sourceTitle + " on " + parameterName_,
                              canChange ? "Pick a different source" : "This source cannot be swapped here");
    nameButton_.setEnabled(canChange);
    strip_.refresh();
    name(shape_, who + " shape");
    name(syncRate_, who + " sync rate");
    name(*rateHz_, who + " rate");
    name(sync_, who + " sync");
    const auto fold = info_.sourceTitle + (parameterName_.isNotEmpty() ? " on " + parameterName_ : juce::String());
    foldArrow_.setStateWithText(!collapsed_, (collapsed_ ? "Expand " : "Collapse ") + fold,
                                (collapsed_ ? "Expand " : "Collapse ") + fold +
                                    (collapsed_ ? " (Right arrow on the row)" : " (Left arrow on the row)"));
}

void ModulatorRow::setCollapsed(bool collapsed) {
    if (collapsed_ == collapsed)
        return;
    collapsed_ = collapsed;
    applyNames();
}

void ModulatorRow::setCompact(bool compact) {
    if (compact_ == compact)
        return;
    compact_ = compact;
    applyCompact();
}

bool ModulatorRow::isCrowdedAt(int titleLineHeight) noexcept {
    return titleLineHeight > 0 && titleLineHeight < kMinLineHeight;
}

// Fully one line: folded, or eased all the way into the crowded look. While the ease runs (0 < crowdMix_ < 1) the row
// still has its controls, fading, so nothing but the fold decides "compact" until it lands.
bool ModulatorRow::isCompactLook() const noexcept { return compact_ || crowdMix_ >= 1.0f; }

// 1 for a folded row (the fold tween clips it; its look lands at once), else how far the crowded ease has got.
float ModulatorRow::lookMix() const noexcept { return compact_ ? 1.0f : crowdMix_; }

// A row too short for three lines takes the folded look whatever its saved fold. The owner eases the crossing
// (setCrowdMix on its block motion clock, TimelineAutomationLanesBlockMotion.cpp); a row with no owner lands at once.
void ModulatorRow::setTitleLineHeight(int height, bool landLook) {
    if (titleLineHeight_ == height)
        return;
    const bool first = titleLineHeight_ == 0;
    titleLineHeight_ = height;
    if (!isCrowdedAt(height) && height > 0)
        openLineHeight_ = height;
    const bool crowded = isCrowdedAt(height);
    if (crowded != crowdTarget_) {
        crowdTarget_ = crowded;
        if (crowded)
            moveFocusOffControls();
        if (landLook || first) {
            setCrowdMix(crowded ? 1.0f : 0.0f);
            return;
        }
    }
    resized();
}

// Focus inside a control that is about to hide moves to the row, so the keyboard keeps its place.
void ModulatorRow::moveFocusOffControls() {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused != nullptr && focused != this && isParentOf(focused) && focused != &foldArrow_)
        grabKeyboardFocus();
}

void ModulatorRow::setCrowdMix(float mix) {
    mix = juce::jlimit(0.0f, 1.0f, mix);
    if (crowdMix_ == mix)
        return;
    const bool lookBefore = isCompactLook();
    crowdMix_ = mix;
    if (isCompactLook() != lookBefore)
        applyCompact();
    else {
        resized();
        repaint();
    }
    applyCrowdAlpha();
}

// The controls fade with the ease (a folded row keeps them whole: the fold clips them away).
void ModulatorRow::applyCrowdAlpha() {
    const float alpha = compact_ ? 1.0f : 1.0f - crowdMix_;
    for (auto* part : sourceParts())
        if (part != &nameButton_ && !(swap_ != nullptr && swap_->holdsHidden(*part)) && part->getAlpha() != alpha &&
            !isSwapMotionRunning())
            part->setAlpha(alpha);
}

// A folded row shows its title and amount only. Focus inside a control that is about to hide moves to the row, so the
// keyboard keeps its place.
void ModulatorRow::applyCompact() {
    if (info_.isLfo) {
        if (isCompactLook())
            moveFocusOffControls();
        applySourceKind();
        refreshValues(); // the sync-rate combo or the Hz bar, whichever the mode shows
    }
    resized();
    repaint();
}

void ModulatorRow::resized() {
    auto bounds = getLocalBounds().withTrimmedLeft(kIndent + kStripeWidth + kPadding).withTrimmedRight(kPadding);
    // A crowded row is one line: the title takes the whole row. Easing into it, the title line grows from the
    // three-line one (frozen at the last uncrowded size, so the controls keep their shape while they fade) to the whole
    // row, and the lines below it are pushed out of the row.
    const float mix = lookMix();
    const int threeLine = titleLineHeight_ > 0 ? (isCrowdedAt(titleLineHeight_) ? openLineHeight_ : titleLineHeight_)
                                               : bounds.getHeight() / 3;
    const int lineHeight =
        mix >= 1.0f ? bounds.getHeight()
                    : threeLine + (int)std::lround((double)(juce::jmax(bounds.getHeight(), threeLine) - threeLine) *
                                                   (double)mix);
    auto title = bounds.removeFromTop(lineHeight);
    auto middle = bounds.removeFromTop(lineHeight);
    bounds.setHeight(juce::jmax(bounds.getHeight(), lineHeight)); // while the row tweens, the last line is clipped
    // The fold arrow sits in the gutter left of the stripe, so the marker and the name line up with a lane header's.
    const juce::Rectangle<int> arrow(0, title.getY(), kIndent, title.getHeight());
    foldArrow_.setBounds(arrow.withSizeKeepingCentre(juce::jmin(arrow.getWidth(), TrackFoldArrow::kSize),
                                                     juce::jmin(arrow.getHeight(), TrackFoldArrow::kSize)));
    marker_.setBounds(title.removeFromLeft(LaneMarkerIcon::kSize)
                          .withSizeKeepingCentre(LaneMarkerIcon::kSize, LaneMarkerIcon::kSize));
    title.removeFromLeft(kMarkerGap);
    // The right end of the title line: the shape picture (open) gives way to the folded amount (one line), which are
    // painted at the edge and cross-fade; the room the chips leave moves from one to the other, and the picture shrinks
    // into what is left beside them, so nothing overlaps on the way.
    const int openRoom = info_.isLfo ? kShapeIconWidth : 0;
    const int foldedRoom = amount_.has_value() ? kAmountTextWidth : 0;
    const int room = (int)std::lround((double)openRoom + (double)(foldedRoom - openRoom) * (double)mix);
    compactAmountArea_ = {};
    amountArea_ = {};
    if (mix > 0.0f && amount_.has_value())
        compactAmountArea_ = title.withTrimmedLeft(title.getWidth() - kAmountTextWidth);
    if (mix < 1.0f && info_.isLfo) {
        shapeIcon_.setBounds(
            title.withTrimmedLeft(title.getWidth() - room).withWidth(juce::jmin(kShapeIconWidth, room)).reduced(0, 1));
        layoutLfoControls(middle, bounds);
    } else if (mix < 1.0f) {
        layoutAmount(middle);
    }
    title.removeFromRight(room);
    // The chips take the title line's right end (after the shape picture and the folded amount), leaving the name
    // some room.
    const int chipSize = juce::jmin(LaneControlChip::kSize, title.getHeight());
    strip_.setChipSize(chipSize);
    const int stripWidth = juce::jmin(strip_.preferredWidth(), juce::jmax(chipSize, title.getWidth() - kMinNameWidth));
    strip_.setBounds(title.removeFromRight(stripWidth));
    // The outside-macro sign sits right after the name, so the name gives up room for it.
    const int markRoom = outsideMark_.isVisible() ? ModulatorOutsideMark::kSize + kMarkerGap : 0;
    const auto button =
        title.withWidth(juce::jmin(nameButton_.getPreferredWidth(), juce::jmax(0, title.getWidth() - markRoom)));
    nameButton_.setBounds(
        button.withSizeKeepingCentre(button.getWidth(), juce::jmin(button.getHeight(), kNameButtonHeight)));
    const juce::Rectangle<int> mark(button.getRight() + kMarkerGap, title.getY(), ModulatorOutsideMark::kSize,
                                    title.getHeight());
    outsideMark_.setBounds(mark.withSizeKeepingCentre(ModulatorOutsideMark::kSize, ModulatorOutsideMark::kSize));
    strip_.placeTray(getBounds());
    // The lines pushed down by the growing title are cut at the row's bottom edge, so no part sits outside the row.
    if ((mix > 0.0f || crowdTarget_) && mix < 1.0f)
        for (auto* part : sourceParts())
            if (part != &nameButton_)
                part->setBounds(part->getBounds().getIntersection(getLocalBounds()));
}

// What a scenario reads with getState: the look the row shows, its saved fold, whether a source swap is moving and
// whether the name button is as wide as the name needs.
void ModulatorRow::addTestModeState(juce::DynamicObject& into) const {
    into.setProperty("compactLook", isCompactLook());
    into.setProperty("crowdMix", crowdMix_);
    into.setProperty("collapsed", collapsed_);
    into.setProperty("swapRunning", isSwapMotionRunning());
    into.setProperty("swapsStarted", swapsStarted_);
    into.setProperty("sourceTitle", info_.sourceTitle);
    into.setProperty("nameFits", nameButton_.getWidth() >= nameButton_.getPreferredWidth());
}

void ModulatorRow::moved() {
    strip_.placeTray(getBounds());
    strip_.repositionRow();
}

// Line 2: the shape combo at the width its longest choice needs (the app's own sizing rule), then the
// rate in what is left. Line 3: Sync, then the amount. Nothing is clipped at the default column width.
void ModulatorRow::layoutLfoControls(juce::Rectangle<int> shapeLine, juce::Rectangle<int> amountLine) {
    // The rate combo's longest name ("1/128D") is reserved first, so the shape never takes its room.
    const int rateFit = synth::theme::AppLookAndFeel::comboBoxWidthToFitItems(syncRate_);
    const int shapeWidth = juce::jmin(synth::theme::AppLookAndFeel::comboBoxWidthToFitItems(shape_),
                                      shapeLine.getWidth() * 3 / 5, shapeLine.getWidth() - rateFit - kGap);
    shape_.setBounds(shapeLine.removeFromLeft(shapeWidth).reduced(0, 1));
    shapeLine.removeFromLeft(kGap);
    const int rateWidth = juce::jmin(rateFit, shapeLine.getWidth());
    syncRate_.setBounds(shapeLine.withWidth(rateWidth).reduced(0, 1));
    rateTextArea_ = shapeLine.removeFromRight(kRateTextWidth);
    rateHz_->setBounds(shapeLine.reduced(0, 3));

    sync_.setBounds(amountLine.removeFromLeft(kSyncWidth).reduced(0, 1));
    amountLine.removeFromLeft(kGap);
    layoutAmount(amountLine);
}

void ModulatorRow::layoutAmount(juce::Rectangle<int> line) { amountArea_ = line; }

void ModulatorRow::setTrackColour(juce::Colour colour) {
    const bool restored = colourGlide_->takeRestore(); // every sync, so a changed colour is told apart from a restore
    if (trackColour_ == colour)
        return;
    noteTrackColour(*colourGlide_, 0, trackColour_.value_or(colour), colour, restored);
    trackColour_ = colour;
    repaint();
}

void ModulatorRow::setAmount(std::optional<double> amount) {
    const auto before = getAmountText();
    const bool hadAmount = amount_.has_value();
    amount_ = amount;
    if (lookMix() > 0.0f && hadAmount != amount_.has_value())
        resized(); // the folded row's title line gives the readout room only while there is one
    if (getAmountText() != before)
        repaint();
}

juce::String ModulatorRow::getAmountText() const { return amount_.has_value() ? amountText(*amount_) : juce::String(); }

// The track's colour, pushed to a readable contrast on the row's surface; the mod-wire colour until the
// owner has said which track the row is on.
juce::Colour ModulatorRow::readableTrackColour() const {
    return readableOn(colourGlide_->drawn(0, trackColour_.value_or(info_.colour)), coloursFor(*this).surface);
}

void ModulatorRow::paint(juce::Graphics& g) {
    const auto colours = coloursFor(*this);
    g.fillAll(colours.surface);
    g.setColour(colours.border);
    g.drawHorizontalLine(getHeight() - 1, (float)kIndent, (float)getWidth());
    const auto accent = readableTrackColour();
    g.setColour(accent.withAlpha(0.45f));
    g.fillRect(kIndent, 0, kStripeWidth, getHeight());

    // The amount is read on the title line once the row is one line, and on its own line while it has three; the two
    // cross-fade while the row eases between them.
    const float mix = lookMix();
    if (mix > 0.0f && amount_.has_value() && !compactAmountArea_.isEmpty()) {
        g.setFont(juce::Font(juce::FontOptions(kValueFontSize)));
        g.setColour(accent.withMultipliedAlpha(mix));
        g.drawText(getAmountText(), compactAmountArea_, juce::Justification::centredRight, false);
    }
    if (mix < 1.0f && amount_.has_value() && !amountArea_.isEmpty()) {
        g.setFont(juce::Font(juce::FontOptions(kValueFontSize)));
        g.setColour(colours.textMuted.withMultipliedAlpha(1.0f - mix));
        g.drawText("Amount", amountArea_, juce::Justification::centredLeft, false);
        g.setColour(accent.withMultipliedAlpha(1.0f - mix));
        g.drawText(getAmountText(), amountArea_.withTrimmedLeft(amountArea_.getWidth() - kAmountTextWidth),
                   juce::Justification::centredRight, false);
    }
}

// The value text sits on the bars, and every Tab stop shows the shared accent ring over whatever its
// look-and-feel draws, so focus reads the same on every control in the row.
void ModulatorRow::paintOverChildren(juce::Graphics& g) {
    synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this);
    if (lift_ > 0.0f) {
        g.setColour(juce::Colours::white.withAlpha(0.05f * lift_));
        g.fillRect(getLocalBounds());
        g.setColour(synth::theme::themeOf(*this).colors.accent.withMultipliedAlpha(lift_));
        g.drawRect(getLocalBounds(), 1);
    }
    if (const float edit = strip_.editAmount(); edit > 0.0f) {
        const auto outlineAccent = synth::theme::themeOf(*this).colors.accent;
        const auto outline = getLocalBounds().withTrimmedLeft(kIndent);
        g.setColour(outlineAccent.withMultipliedAlpha(0.22f * edit));
        g.drawRect(outline.reduced(1), 2);
        g.setColour(outlineAccent.withMultipliedAlpha(edit));
        g.drawRect(outline, 1);
    }
    const auto text = coloursFor(*this).text;
    paintSliderValue(g, *rateHz_, rateTextArea_, text.withMultipliedAlpha(rateHz_->getAlpha()));
    for (auto* child : getChildren())
        if (child->isVisible() && child != &shapeIcon_ && child != &foldArrow_ && child != &nameButton_ &&
            child != &marker_ && child != &strip_) // the arrow, the name button and the chips paint their own ring
            synth::ui::paintFocusRing(g, child->getBounds().toFloat().expanded(1.0f), *child, 3.0f);
}

} // namespace synth::ui
