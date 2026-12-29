// Concern: the modulator row's construction, names, layout and paint. The edits, the live-value refresh and
// the menu live in ModulatorRowEdits.cpp; the band in the lanes region is ModulatorBand.
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/SelectedValueEntry.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRateLine.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.h"

#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/CardBody/CardBodySwapMotion.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPopover.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorAmountLane.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackColour.h"

namespace synth::ui {

namespace {
constexpr int kPadding = 4;
constexpr int kGap = 2;
constexpr int kChipSize = 18;
constexpr int kAmountTextWidth = 34; // "-100%"
constexpr int kSelectedWidth = 58;   // "12 points"
constexpr double kSlotGlideMs = 160.0;
constexpr int kMarkerGap = 2; // between the marker and the name button, whose own padding makes the rest
constexpr int kNameButtonHeight = 20;
constexpr float kAmountFontSize = 9.5f;
constexpr int kMinNameWidth = 40; // px of the title kept for the name when the chips want more

struct RowColours {
    juce::Colour surface;
    juce::Colour border;
};

RowColours coloursFor(const juce::Component& c) {
    const auto& t = synth::theme::themeOf(c).colors;
    return {t.surface, t.border};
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
    , shape_(std::make_unique<ModulatorShapeBox>())
    , rateLine_(std::make_unique<ModulatorRateLine>())
    , strip_(LaneControlKind::Mod, controls, controlActions()) {
    colourGlide_ = std::make_unique<RestoredColourGlide>(*this);
    setComponentID("modulatorRow");
    // The row is a keyboard stop of its own, like a lane header (Up/Down walk the track list through it). A press does
    // not grab focus (it may become a drag); a plain click on the row, not on a control, takes it on release.
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    addAndMakeVisible(marker_);
    marker_.addMouseListener(this, false);
    addAndMakeVisible(nameButton_);
    addChildComponent(selectedReadout_);
    valueEntry_ = std::make_unique<SelectedValueEntry>(*this, selectedReadout_);
    selectedReadout_.setParameterName(parameterName + " amount");
    selectedReadout_.addMouseListener(this, false); // for the row menu on a right-click
    addChildComponent(outsideMark_);
    outsideMark_.addMouseListener(this, false);
    nameButton_.onClick = [this] { openChangeSourcePicker(); };
    addAndMakeVisible(strip_);
    strip_.onPreferredWidthChanged = [this] { resized(); };
    nameButton_.onPreferredWidthChanged = [this] { resized(); };
    strip_.onEditLookChanged = [this] { repaint(); };
    strip_.onContextMenu = [this](juce::Point<int> screen) { showMenuAt(contextMenuOptionsAtPoint(screen)); };
    // Tab goes along the top line, then the line below it.
    nameButton_.setExplicitFocusOrder(1);
    selectedReadout_.setExplicitFocusOrder(2);
    strip_.setExplicitFocusOrder(3);
    shape_->setExplicitFocusOrder(4);
    rateLine_->setExplicitFocusOrder(5);
    if (info_.isLfo)
        initLfoControls();
    stateProbe_ =
        std::make_unique<ModulatorRowStateProbe>([this](juce::DynamicObject& into) { addTestModeState(into); });
    addAndMakeVisible(*stateProbe_);
    stateProbe_->setBounds(0, 0, 1, 1);
    applyNames();
    refreshValues();
}

// As ~ModulatorBand: an End that names no parameter only closes the undo step.
ModulatorRow::~ModulatorRow() {
    if (dragging_ != nullptr)
        edit(info_.sourceUuid, {}, 0.0f, ParameterEditPhase::End);
}

ModulatorShapeBox& ModulatorRow::getShapeCombo() noexcept { return *shape_; }
NoteLengthBox& ModulatorRow::getSyncRateCombo() noexcept { return rateLine_->getNoteBox(); }
juce::Slider& ModulatorRow::getRateSlider() noexcept { return rateLine_->getRateSlider(); }
juce::ToggleButton& ModulatorRow::getSyncToggle() noexcept { return rateLine_->getSync(); }
ModulatorShapeIcon& ModulatorRow::getShapeIcon() noexcept { return shape_->getIcon(); }

// Tab reaches every control; a click on these does not move focus off the clips, whose Cmd+X/C/V the app
// routes by where real focus sits.
void ModulatorRow::initLfoControls() {
    if (lfoControlsBuilt_)
        return;
    lfoControlsBuilt_ = true;
    shape_->setMouseClickGrabsKeyboardFocus(false);
    for (juce::Component* c :
         std::initializer_list<juce::Component*>{shape_.get(), &getSyncRateCombo(), &getRateSlider(), &getSyncToggle()})
        c->addKeyListener(this);
    addAndMakeVisible(*shape_);
    addAndMakeVisible(*rateLine_);
    rateLine_->onFocusLeaving = [this] { grabKeyboardFocus(); };
    shape_->onContextMenu = [this](juce::Point<int> screen) { showMenuAt(contextMenuOptionsAtPoint(screen)); };

    // Every edit names the LFO the row shows at the time: setRouting may re-bind the row to another one.
    shape_->onChange = [this] {
        shape_->showShape(shape_->getSelectedId() - 1);
        edit(info_.sourceUuid, "shape", (float)(shape_->getSelectedId() - 1), ParameterEditPhase::Once);
    };
    wireSmoothEdits();
    if (host_ != nullptr && host_->getLfoCurves() != nullptr)
        shape_->onDraw = [this] { openFormulaBox(); };
    auto& note = getSyncRateCombo();
    note.onChange = [this, &note] {
        edit(info_.sourceUuid, "rateSync", (float)(note.getSelectedId() - 1), ParameterEditPhase::Once);
    };
    auto& sync = getSyncToggle();
    sync.onClick = [this, &sync] {
        edit(info_.sourceUuid, "mode", sync.getToggleState() ? 1.0f : 0.0f, ParameterEditPhase::Once);
        refreshValues(); // swaps the note menu and the Hz bar
    };
    wireDragEdits(getRateSlider(), "rateHz", [](double v) { return (float)v; });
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

// A routing replaced in place (Change source, Change parameter, the undo of either) keeps its row, so focus, the
// height and the slot stay; only what names or drives the source changes. When the source itself changed, the parts
// that show it (the name, the wave button, the rate line) are pictured first, then the row re-binds and re-lays out at
// once, and the pictures shrink away before the new parts grow in: animation.md "Controls swapping in place". It lands
// at once off screen, under Reduce Motion or with Animations off.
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
    rateLine_->setSynced(rateLine_->isSynced(), true); // the swap brings the line in whole, not mid cross-fade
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
        applySourceKind(); // what the motion held hidden shows now
        refreshValues();
    };
    // A forced test swap runs on the test's clock: real frames would land it during a slow runner's message loop.
    if (forceSwapForTest_)
        swap_->holdForTest(std::move(landed));
    else
        swap_->run(std::move(landed));
}

// The wave button and the rate line show for an LFO source only.
void ModulatorRow::applySourceKind() {
    if (!lfoControlsBuilt_)
        return;
    setPartVisible(*shape_, info_.isLfo);
    setPartVisible(*rateLine_, info_.isLfo);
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
        parts.insert(parts.end(), {shape_.get(), rateLine_.get()});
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
    shape_->setControlName(who + " shape");
    name(getSyncRateCombo(), who + " sync rate");
    name(getRateSlider(), who + " rate");
    getSyncToggle().setTitle(who + " sync");
    getSyncToggle().setTooltip(actiontext::kSyncTip);
}

void ModulatorRow::setFullHeight(int height) {
    if (fullHeight_ == height)
        return;
    fullHeight_ = height;
    applyLineOpacity();
}

void ModulatorRow::applyLineOpacity() {
    rateLine_->setLineOpacity(ModulatorRateLine::opacityAt(fullHeight_ > 0 ? fullHeight_ : getHeight()));
}

bool ModulatorRow::hasControlAt(juce::Point<int> point) const {
    for (const auto* c : std::initializer_list<const juce::Component*>{&nameButton_, &strip_, shape_.get()})
        if (c->isVisible() && c->getBounds().contains(point))
            return true;
    return rateLine_->isVisible() && rateLine_->hasControlAt(point - rateLine_->getPosition());
}

// Both lines are measured from the top edge and never from the height, so a row being dragged or eased to another
// height moves nothing.
void ModulatorRow::resized() {
    auto bounds = getLocalBounds().withTrimmedLeft(kIndent + kStripeWidth + kPadding).withTrimmedRight(kPadding);
    auto title = bounds.removeFromTop(kTopLineHeight).withHeight(kTopLineHeight);
    if (info_.isLfo)
        rateLine_->setBounds(bounds.withHeight(juce::jmin(bounds.getHeight(), ModulatorRateLine::kHeight)));
    applyLineOpacity();
    marker_.setBounds(title.removeFromLeft(LaneMarkerIcon::kSize)
                          .withSizeKeepingCentre(LaneMarkerIcon::kSize, LaneMarkerIcon::kSize));
    title.removeFromLeft(kMarkerGap);
    // A source with no wave button keeps its place empty, so the amounts of a lane's rows stand in one column.
    const auto wave = title.removeFromRight(ModulatorShapeBox::kWidth);
    if (info_.isLfo)
        shape_->setBounds(wave.withSizeKeepingCentre(ModulatorShapeBox::kWidth, ModulatorShapeBox::kHeight));
    title.removeFromRight(kGap);
    const int amountWidth = kAmountTextWidth + juce::roundToInt(slotExtra_);
    amountArea_ = amount_.has_value() ? title.removeFromRight(amountWidth) : juce::Rectangle<int>();
    selectedReadout_.setBounds(amountArea_);
    // The chips take the right end of what is left, leaving the name some room.
    strip_.setChipSize(kChipSize);
    const int stripWidth = juce::jmin(strip_.preferredWidth(), juce::jmax(kChipSize, title.getWidth() - kMinNameWidth));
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
}

// What a scenario reads with getState: how much of the rate line shows and which rate control it holds, whether
// a source swap is moving and whether the name button is as wide as the name needs.
void ModulatorRow::addTestModeState(juce::DynamicObject& into) const {
    into.setProperty("lineOpacity", rateLine_->getLineOpacity());
    into.setProperty("lineLive", info_.isLfo && rateLine_->isLive());
    into.setProperty("synced", rateLine_->isSynced());
    into.setProperty("noteShare", rateLine_->getNoteShare());
    into.setProperty("swapRunning", isSwapMotionRunning());
    into.setProperty("swapsStarted", swapsStarted_);
    into.setProperty("sourceTitle", info_.sourceTitle);
    into.setProperty("nameFits", nameButton_.getWidth() >= nameButton_.getPreferredWidth());
}

void ModulatorRow::moved() {
    strip_.placeTray(getBounds());
    strip_.repositionRow();
}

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
    if (hadAmount != amount_.has_value())
        resized(); // the top line gives the readout room only while there is one
    if (getAmountText() != before)
        repaint();
}

// The slot takes the amount's place only while a point is selected. It is shown before its text is set, so the
// colour eases in.
void ModulatorRow::setSelectedAmount(const std::optional<juce::String>& text) {
    if (text.has_value())
        selectedReadout_.setVisible(true);
    selectedReadout_.setSelectedText(text);
    selectedReadout_.setVisible(text.has_value());
    const bool several = text.has_value() && text->endsWith("points");
    glideSlotTo(several ? (float)(kSelectedWidth - kAmountTextWidth) : 0.0f);
    repaint();
}

// "3 points" needs more room than a percent: the chips and name ease over to make it.
void ModulatorRow::glideSlotTo(float extra) {
    if (juce::approximatelyEqual(extra, slotTarget_))
        return;
    slotTarget_ = extra;
    const auto apply = [this](float value) {
        slotExtra_ = value;
        resized();
        repaint();
    };
    if (!isShowing() || prefersReducedMotion()) {
        slotDriver_.stop(slotUpdater_);
        apply(extra);
        return;
    }
    const float from = slotExtra_;
    slotDriver_.start(
        slotUpdater_, kSlotGlideMs, easeOutCubic, [apply, from, extra](float t) { apply(from + (extra - from) * t); },
        [apply, extra] { apply(extra); });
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

    if (amount_.has_value() && !selectedReadout_.isVisible()) {
        g.setFont(juce::Font(juce::FontOptions(kAmountFontSize)));
        g.setColour(accent);
        g.drawText(getAmountText(), amountArea_, juce::Justification::centredRight, false);
    }
}

// Every control paints its own focus ring; this is the row's.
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
}

} // namespace synth::ui
