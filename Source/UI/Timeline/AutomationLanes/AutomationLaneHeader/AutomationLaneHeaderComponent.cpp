// Concern: the automation lane header's construction, doc refresh, value readout, layout and paint.
// The record-mode and lane menu actions live in AutomationLaneHeaderMenu.cpp, the control chips' actions in
// AutomationLaneHeaderControls.cpp, the parameter pickers in AutomationLaneHeaderParameterPicker.cpp.
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/RenameKey.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/SelectedValueEntry.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorAmountLane.h"

#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/LaneHand/LaneHandMark.h"
#include "UI/Timeline/DrawnMuted.h"

namespace synth::ui {

namespace {
constexpr int kPadding = 4;
constexpr int kMinNoteWidth = 40; // px of the module note kept when the chips want more
constexpr float kStripeAlpha = 0.45f;
constexpr int kMarkerGap = 2; // between the marker and the name button, whose own padding makes the rest
constexpr int kNameButtonHeight = 20;
constexpr int kTwoLineMinHeight = 28; // a lower row is one line, so the name is never squeezed
constexpr int kMinNameButtonWidth = 60;
constexpr int kSharedMarkWidth = 14;
constexpr float kModuleFontSize = 9.5f;

struct LaneHeaderColours {
    juce::Colour surface;
    juce::Colour border;
    juce::Colour text;
    juce::Colour textMuted;
};

LaneHeaderColours coloursFor(const juce::Component& c) {
    const auto& t = synth::theme::themeOf(c).colors;
    return {t.surface, t.border, t.textPrimary, t.textMuted};
}
} // namespace

AutomationLaneHeaderComponent::~AutomationLaneHeaderComponent() = default;

AutomationLaneHeaderComponent::AutomationLaneHeaderComponent(synth::TimelineDoc& doc, synth::LaneId lane,
                                                             TrackHeaderHost* host, AppUndoManager* undo,
                                                             LaneControlSet* controls)
    : doc_(doc)
    , laneId_(lane)
    , host_(host)
    , undo_(undo)
    , hand_(std::make_unique<LaneHandMark>(*this))
    , strip_(LaneControlKind::Automation, controls, controlActions()) {
    colourGlide_ = std::make_unique<RestoredColourGlide>(*this);
    setComponentID("automationLaneHeader");
    // The row is a keyboard stop of its own (Up/Down walk the track list through it). A press does not grab focus (it
    // may become a reorder drag); a plain click on the row, not on a control, takes it on release (see mouseUp).
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    colourGlide_->setUndoManager(undo);

    addAndMakeVisible(marker_);
    marker_.setTooltip("Automation lane: drawn changes over time");
    marker_.addMouseListener(this, false);
    addAndMakeVisible(nameButton_);
    nameButton_.onClick = [this] { openChangeParameterPicker(); };

    addAndMakeVisible(strip_);
    strip_.onPreferredWidthChanged = [this] { resized(); };
    nameButton_.onPreferredWidthChanged = [this] { resized(); };
    strip_.onEditLookChanged = [this] { repaint(); };
    strip_.onContextMenu = [this](juce::Point<int> screen) { showMenuAt(contextMenuOptionsAtPoint(screen)); };

    addAndMakeVisible(readout_);
    valueEntry_ = std::make_unique<SelectedValueEntry>(*this, readout_);
    // The readout takes mouse clicks (for its tooltip), so a right-click on it is forwarded here to open the menu.
    readout_.addMouseListener(this, false);

    hand_->onFrame = [this] { showHandAmount(); };
    refreshFromDoc();
}

// Names, colour and record mode are document state, so every doc notification re-reads them; the
// combo is set without a notification because it is reflecting the doc, not editing it.
void AutomationLaneHeaderComponent::refreshFromDoc() {
    const auto* lane = doc_.getLane(laneId_);
    if (lane == nullptr)
        return;
    const auto labels = laneLabelsFor(*lane, host_);
    parameterName_ = labels.parameter;
    moduleName_ = labels.module;
    setTitle(labels.modulation ? labels.spoken + " amount lane" : parameterName_ + " automation lane");
    setDescription(spokenDescription());
    getProperties().set(kRenameNodeProperty, labels.modulation ? juce::String() : lane->nodeUuid);
    nameButton_.setName(parameterName_);
    nameButton_.setActionText("Change parameter of " + parameterName_, "Pick a different parameter");
    readout_.setParameterName(parameterName_);
    const auto wasColour = trackColour_;
    trackColour_ = laneColourFor(doc_, laneId_, coloursFor(*this).textMuted, host_);
    noteTrackColour(*colourGlide_, 0, wasColour, trackColour_, colourGlide_->takeRestore());

    strip_.refresh();
    marker_.setKind(labels.modulation ? LaneMarkerIcon::Kind::Mod : LaneMarkerIcon::Kind::Automation);
    setTooltip(labels.full + " lane: right-click, Shift+F10 or Return for the lane menu. Drag to reorder");
    // A modulation whose source is gone has nothing to move, so it offers delete only.
    applyTargetGone(labels.targetGone, lane->paramId != kAmountParamId || canPickParameter());
    resized(); // the name button is as wide as the name
    repaint();
}

// A rename, or a second module of a kind numbering the first, changes the graph and not the doc.
void AutomationLaneHeaderComponent::refreshNames() {
    const auto* lane = doc_.getLane(laneId_);
    if (lane == nullptr)
        return;
    const auto labels = laneLabelsFor(*lane, host_);
    if (labels.parameter != parameterName_ || labels.module != moduleName_ || labels.targetGone != targetGone_)
        refreshFromDoc();
}

// The two ways out of a lane with nothing to drive take the chips' place: another control, or delete.
void AutomationLaneHeaderComponent::applyTargetGone(bool gone, bool canChoose) {
    targetGone_ = gone;
    strip_.setVisible(!gone);
    if (!gone) {
        chooseChip_.reset();
        deleteChip_.reset();
        return;
    }
    if (!canChoose)
        chooseChip_.reset(); // the source went after the target
    if (deleteChip_ != nullptr && (chooseChip_ != nullptr) == canChoose)
        return;
    const auto colour = synth::theme::themeOf(*this).colors.warning;
    const auto make = [this, colour](LaneControl control, const juce::String& name, std::function<void()> click) {
        auto chip = std::make_unique<LaneControlChip>(control, LaneControlKind::Automation);
        chip->setIconColour(colour);
        chip->setTitle(name);
        chip->setTooltip(name);
        chip->onClick = std::move(click);
        addAndMakeVisible(*chip);
        return chip;
    };
    if (canChoose)
        chooseChip_ =
            make(LaneControl::ChangeParameter, "Choose a new control", [this] { openChangeParameterPicker(); });
    deleteChip_ = make(LaneControl::Remove, "Delete lane", [this] { applyMenuChoice(kDeleteLaneMenuId); });
}

// Driven from the panel's existing transport poll, never a timer of its own; the text comparison
// keeps an unchanged value from costing a repaint even when the beat moved.
void AutomationLaneHeaderComponent::setReadoutBeat(double beat) {
    const auto* lane = doc_.getLane(laneId_);
    if (lane == nullptr)
        return;
    const auto text = laneValueText(*lane, laneValueAt(*lane, beat), host_);
    if (text == valueText_)
        return;
    valueText_ = text;
    readout_.setPlayheadText(text);
}

void AutomationLaneHeaderComponent::setSelectedPointValue(const std::optional<juce::String>& text) {
    readout_.setSelectedText(text);
}

void AutomationLaneHeaderComponent::setSharedWith(const juce::String& trackNames) {
    if (trackNames == sharedWith_)
        return;
    sharedWith_ = trackNames;
    setDescription(spokenDescription());
    resized();
    repaint();
}

void AutomationLaneHeaderComponent::resized() {
    auto bounds = getLocalBounds();
    bounds.removeFromLeft(kIndent + kStripeWidth + kPadding);
    bounds.removeFromRight(kPadding);
    const bool oneLine = getHeight() < kTwoLineMinHeight;
    auto top = bounds.removeFromTop(oneLine ? bounds.getHeight() : bounds.getHeight() / 2);
    auto bottom = bounds;
    if (oneLine) { // the chips fold into "more" at the line's end; the value gives way before the name does
        const int chipSize = juce::jmin(LaneControlChip::kSize, top.getHeight());
        strip_.setChipSize(chipSize);
        strip_.setBounds(top.removeFromRight(chipSize));
        const bool fits = top.getWidth() - kReadoutWidth - LaneMarkerIcon::kSize - kMarkerGap >= kMinNameButtonWidth;
        readout_.setBounds(fits ? top.removeFromRight(kReadoutWidth) : juce::Rectangle<int>());
    } else {
        readout_.setBounds(top.removeFromRight(kReadoutWidth));
        // The chips take the bottom line's right end, as wide as the set wants but leaving the module note some room.
        const int chipSize = juce::jmin(LaneControlChip::kSize, bottom.getHeight());
        strip_.setChipSize(chipSize);
        const int stripWidth =
            juce::jmin(strip_.preferredWidth(), juce::jmax(chipSize, bottom.getWidth() - kMinNoteWidth));
        strip_.setBounds(bottom.removeFromRight(stripWidth));
    }
    const int markerSize = juce::jmin(LaneMarkerIcon::kSize, top.getHeight()); // a short row keeps it inside
    marker_.setBounds(top.removeFromLeft(LaneMarkerIcon::kSize).withSizeKeepingCentre(markerSize, markerSize));
    top.removeFromLeft(kMarkerGap);
    const int markRoom = sharedWith_.isEmpty() ? 0 : kSharedMarkWidth;
    const auto button = top.withWidth(juce::jmin(nameButton_.getPreferredWidth(), top.getWidth() - markRoom));
    sharedArea_ = markRoom > 0 ? top.withTrimmedLeft(button.getWidth()).withWidth(markRoom) : juce::Rectangle<int>();
    nameArea_ = button.withSizeKeepingCentre(button.getWidth(), juce::jmin(button.getHeight(), kNameButtonHeight));
    nameButton_.setBounds(nameArea_);
    noteArea_ = bottom.withTrimmedLeft(LaneMarkerIcon::kSize + kMarkerGap + LaneNameButton::kPadding)
                    .withTrimmedRight(kPadding);
    strip_.placeTray(getBounds());
    if (deleteChip_ != nullptr) { // on the note's line, or the name's when the row has one line only
        auto line = noteArea_.isEmpty() ? nameArea_.withRight(getWidth() - kPadding) : noteArea_;
        const int size = juce::jmin(LaneControlChip::kSize, line.getHeight());
        deleteChip_->setBounds(line.removeFromRight(size).withSizeKeepingCentre(size, size));
        if (chooseChip_ != nullptr)
            chooseChip_->setBounds(line.removeFromRight(size).withSizeKeepingCentre(size, size));
        noteArea_.setRight(line.getRight());
    }
}

void AutomationLaneHeaderComponent::moved() {
    strip_.placeTray(getBounds());
    strip_.repositionRow();
}

void AutomationLaneHeaderComponent::paint(juce::Graphics& g) {
    const auto colours = coloursFor(*this);
    g.fillAll(colours.surface);
    g.setColour(colours.border);
    g.drawHorizontalLine(getHeight() - 1, (float)kIndent, (float)getWidth());
    g.setColour(getDrawnColour().withAlpha(kStripeAlpha));
    g.fillRect(kIndent, 0, kStripeWidth, getHeight());

    g.setColour(targetGone_ ? synth::theme::themeOf(*this).colors.warning : colours.textMuted);
    g.setFont(juce::Font(juce::FontOptions(kModuleFontSize)));
    g.drawText(moduleName_, noteArea_, juce::Justification::centredLeft, true);

    if (!sharedArea_.isEmpty()) { // two rings, overlapping: more than one track uses this module
        const auto ring = sharedArea_.toFloat().withSizeKeepingCentre(8.0f, 8.0f);
        g.drawEllipse(ring.translated(-2.5f, 0.0f), 1.2f);
        g.drawEllipse(ring.translated(2.5f, 0.0f), 1.2f);
    }
}

// The combo's own focus outline comes from the look-and-feel; the shared accent ring goes over it so
// every control in the row shows focus the same way.
void AutomationLaneHeaderComponent::paintOverChildren(juce::Graphics& g) {
    synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this);
    if (lift_ > 0.0f) {
        const auto accent = synth::theme::themeOf(*this).colors.accent;
        g.setColour(juce::Colours::white.withAlpha(0.05f * lift_));
        g.fillRect(getLocalBounds());
        g.setColour(accent.withMultipliedAlpha(lift_));
        g.drawRect(getLocalBounds(), 1);
    }
    if (const float edit = strip_.editAmount(); edit > 0.0f) {
        const auto accent = synth::theme::themeOf(*this).colors.accent;
        const auto outline = getLocalBounds().withTrimmedLeft(kIndent);
        g.setColour(accent.withMultipliedAlpha(0.22f * edit));
        g.drawRect(outline.reduced(1), 2);
        g.setColour(accent.withMultipliedAlpha(edit));
        g.drawRect(outline, 1);
    }
}

juce::Colour AutomationLaneHeaderComponent::getDrawnColour() const { return colourGlide_->drawn(0, trackColour_); }

} // namespace synth::ui
