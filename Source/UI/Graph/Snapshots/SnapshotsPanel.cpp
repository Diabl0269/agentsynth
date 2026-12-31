// SnapshotsPanel.cpp -- builds, lays out and paints the snapshots panel, and its keyboard. The edits are in
// SnapshotsPanelEdit.cpp, the marks on the ring's knobs in SnapshotsPanelRings.cpp.
#include "SnapshotsPanel.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotListAdapter.h"
#include "SnapshotsCard.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModuleComponent/CardKnobSlider.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/IconButton.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kTitleHeight = 20;
constexpr int kRowHeight = 24;
constexpr int kAddWidth = 108;
constexpr int kMapHeight = 170;
constexpr int kKnobWidth = 58;
constexpr int kKnobHeight = 58;
constexpr int kCaptionHeight = 14;
constexpr int kKnobColumns = 4; // X, Y, the 3D switch, Z
constexpr const char* kHintText = "Save where the knobs are now, change them, then save again";

void styleKnob(juce::Slider& knob) {
    knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 50, 20);
}
} // namespace

SnapshotsPanel::SnapshotsPanel(SnapshotsCard& owner)
    : owner_(owner)
    , close_(std::make_unique<IconButton>("Close snapshots", synth::theme::Glyph::Close, IconButton::Style::Round))
    , add_("Add snapshot") {
    setComponentID("snapshotsPanel");
    setTitle("Snapshots");
    setDescription("Saved knob positions on a map; the ring blends the ones around it");

    for (auto* label : {&title_, &status_, &hint_, &leftOut_}) {
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(*label);
    }
    title_.setFont(synth::theme::AppLookAndFeel::uiSemiBoldFont(13.0f));
    status_.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f));
    status_.setInterceptsMouseClicks(true, false); // its tooltip carries the text a long name cuts
    status_.setMinimumHorizontalScale(1.0f);
    hint_.setFont(synth::theme::AppLookAndFeel::uiFont(13.0f));
    hint_.setText(kHintText, juce::dontSendNotification);
    hint_.setJustificationType(juce::Justification::centred);
    leftOut_.setFont(synth::theme::AppLookAndFeel::uiFont(13.0f));
    leftOut_.setJustificationType(juce::Justification::centred);
    leftOut_.setMinimumHorizontalScale(1.0f);
    leftOut_.setInterceptsMouseClicks(true, false); // for its tooltip
    leftOut_.setComponentID("snapshotsLeftOut");

    close_->setTitle("Close snapshots");
    close_->setComponentID("snapshotsClose");
    close_->setWantsKeyboardFocus(true);
    close_->setMouseClickGrabsKeyboardFocus(false);
    setButtonTooltip(*close_, "Hide the panel; the snapshots stay");
    close_->onClick = [this] { owner_.close(true, true); };
    addAndMakeVisible(*close_);

    add_.setTitle("Add snapshot");
    add_.setComponentID("snapshotsAdd");
    add_.setWantsKeyboardFocus(true);
    add_.onClick = [this] { addSnapshot(); };
    addAndMakeVisible(add_);

    map_.setWords({"Snapshot map", "Snapshot", "Snapshot ring", "ring", "Snap",
                   "double-click empty space to save the knobs as a snapshot there"});
    map_.setComponentID("snapshotMap");
    addChildComponent(map_);
    buildKnobs();
    wireMap();
    buildNotes();
    setSize(kBodyWidth + 2 * kMargin, kBodyHeight + 2 * kMargin); // lays out what was built above
    sync(false);
}

void SnapshotsPanel::buildKnobs() {
    static const char* const tips[] = {"Moves the ring left and right", "Moves the ring up and down",
                                       "Moves the ring in depth"};
    auto& module = owner_.module();
    for (int axis = 0; axis < kAxes; ++axis) {
        const auto i = (size_t)axis;
        params_[i] = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&module, kSnapParamIds[i]));
        auto made = std::make_unique<CardKnobSlider>();
        auto& knob = *made;
        knobs_[i] = std::move(made);
        const auto name = params_[i]->getName(100);
        knob.setComponentID(name);
        knob.setTitle(name);
        knob.setTooltip(name + ". " + tips[axis] + ". Drop a cable here to move it by itself.");
        styleKnob(knob);
        addChildComponent(knob);
        owner_.wireKnob(knob, knob, params_[i]);
        attachments_[i] = std::make_unique<juce::SliderParameterAttachment>(*params_[i], knob);
        knob.glideOnRestore(restoreGlideKey(module, *params_[i]));
        knob.addMouseListener(this, true); // a right press opens the knob's menu
        registry_.add(knob, params_[i]);

        auto& caption = captions_[i];
        caption.setText(name, juce::dontSendNotification);
        caption.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f));
        caption.setJustificationType(juce::Justification::centred);
        caption.setInterceptsMouseClicks(false, false);
        addChildComponent(caption);
    }
    setTogglePillStyle(depth_, true);
    depth_.setTitle("3D");
    depth_.setComponentID("snapshots3D");
    depth_.setWantsKeyboardFocus(true);
    setButtonTooltip(depth_, "Give the map a third direction, Snap Z");
    addChildComponent(depth_);
    if (auto* param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&module, kSnap3DParamId))) {
        depthAttachment_ = std::make_unique<juce::ButtonParameterAttachment>(*param, depth_);
        registry_.add(depth_, param);
        depth_.addMouseListener(this, false);
        depth_.onClick = [this] { sync(); };
    }
    knobFade_ = std::make_unique<FadeVisibility>(
        std::vector<juce::Component*>{knobs_[0].get(), knobs_[1].get(), &captions_[0], &captions_[1], &depth_});
    depthFade_ = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{knobs_[2].get(), &captions_[2]});
    mapFade_.snapTo(false);
    hintFade_.snapTo(false);
    leftOutFade_.snapTo(false);
    leftOutFade_.onFrame = [this] { owner_.panelHeightMoved(); };
    knobFade_->snapTo(false);
    depthFade_->snapTo(false);
}

juce::Rectangle<int> SnapshotsPanel::body() const { return getLocalBounds().reduced(kMargin); }

void SnapshotsPanel::resized() {
    auto area = body().reduced(kPad);
    auto title = area.removeFromTop(kTitleHeight);
    close_->setBounds(title.removeFromRight(kTitleHeight));
    title_.setBounds(title.withTrimmedRight(4));
    area.removeFromTop(6);
    auto row = area.removeFromTop(kRowHeight);
    add_.setBounds(row.removeFromLeft(kAddWidth));
    row.removeFromLeft(6);
    status_.setBounds(row);
    area.removeFromTop(6);
    map_.setBounds(area.removeFromTop(kMapHeight));
    hint_.setBounds(map_.getBounds().reduced(16, 30));
    area.removeFromTop(2);
    auto below = area.withTrimmedTop(kCaptionHeight + kKnobHeight);
    leftOut_.setBounds(below.removeFromTop(leftOutHeight()));
    const auto notes = below.withTrimmedTop(kNotesGap);
    notes_->setBounds(notes.withHeight(juce::jmax(0, notes.getHeight())));
    area.setHeight(kCaptionHeight + kKnobHeight);
    const int column = area.getWidth() / kKnobColumns;
    const auto cell = [&](int index) { return area.withX(area.getX() + index * column).withWidth(column); };
    static constexpr int kColumnOf[] = {0, 1, 3};
    for (int axis = 0; axis < kAxes; ++axis) {
        auto c = cell(kColumnOf[axis]);
        captions_[(size_t)axis].setBounds(c.removeFromTop(kCaptionHeight));
        knobs_[(size_t)axis]->setBounds(c.withSizeKeepingCentre(kKnobWidth, kKnobHeight).withY(c.getY()));
    }
    const int pillW = synth::theme::AppLookAndFeel::togglePillWidth(depth_.getButtonText());
    depth_.setBounds(cell(2).withSizeKeepingCentre(pillW, synth::theme::AppLookAndFeel::kTogglePillHeight));
    syncModDots();
}

void SnapshotsPanel::setPointer(bool onLeftSide, float y) {
    if (pointerLeft_ == onLeftSide && juce::approximatelyEqual(pointerY_, y))
        return;
    pointerLeft_ = onLeftSide;
    pointerY_ = y;
    repaint();
}

/** One path: the rounded body with its small pointer, so the outline has no seam where they meet. */
juce::Path SnapshotsPanel::outline() const {
    const auto b = body().toFloat().reduced(0.5f);
    const float r = synth::theme::themeOf(*this).metrics.cornerRadius;
    const float a = (float)kArrow;
    const float y = juce::jlimit(b.getY() + r + a * 0.7f, b.getBottom() - r - a * 0.7f, pointerY_);
    juce::Path p;
    p.startNewSubPath(b.getX() + r, b.getY());
    p.lineTo(b.getRight() - r, b.getY());
    p.quadraticTo(b.getRight(), b.getY(), b.getRight(), b.getY() + r);
    if (!pointerLeft_) {
        p.lineTo(b.getRight(), y - a * 0.7f);
        p.lineTo(b.getRight() + a, y);
        p.lineTo(b.getRight(), y + a * 0.7f);
    }
    p.lineTo(b.getRight(), b.getBottom() - r);
    p.quadraticTo(b.getRight(), b.getBottom(), b.getRight() - r, b.getBottom());
    p.lineTo(b.getX() + r, b.getBottom());
    p.quadraticTo(b.getX(), b.getBottom(), b.getX(), b.getBottom() - r);
    if (pointerLeft_) {
        p.lineTo(b.getX(), y + a * 0.7f);
        p.lineTo(b.getX() - a, y);
        p.lineTo(b.getX(), y - a * 0.7f);
    }
    p.lineTo(b.getX(), b.getY() + r);
    p.quadraticTo(b.getX(), b.getY(), b.getX() + r, b.getY());
    p.closeSubPath();
    return p;
}

// The shadow's margin and the strip beside the pointer belong to the canvas.
bool SnapshotsPanel::hitTest(int x, int y) { return outline().contains((float)x, (float)y); }

void SnapshotsPanel::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto shape = outline();
    juce::DropShadow(juce::Colours::black.withAlpha(0.35f), 8, {0, 2}).drawForPath(g, shape);
    // Opaque: Neon's surface is translucent, and the cables under the panel would run through its words.
    g.setColour(synth::theme::windowBackgroundFor(theme));
    g.fillPath(shape);
    g.setColour(theme.colors.accent);
    g.strokePath(shape, juce::PathStrokeType(1.0f));
    title_.setColour(juce::Label::textColourId, theme.colors.textPrimary);
    status_.setColour(juce::Label::textColourId, theme.colors.textMuted);
    hint_.setColour(juce::Label::textColourId, theme.colors.textMuted);
    leftOut_.setColour(juce::Label::textColourId, theme.colors.textMuted);
    for (auto& caption : captions_)
        caption.setColour(juce::Label::textColourId, theme.colors.textMuted);
    if (const float shown = notesFade_->progress(); shown > 0.0f) {
        g.setColour(theme.colors.border.withMultipliedAlpha(shown));
        g.fillRect(body().reduced(kPad, 0).withY(notes_->getY() - kNotesGap / 2).withHeight(1));
    }
    if (alive_)
        paintRings(g);
}

void SnapshotsPanel::paintOverChildren(juce::Graphics& g) {
    if (!alive_)
        return;
    if (const float light = flash_.value(); light > 0.0f && flashed_ >= 0 && flashed_ < map_.getNumDots()) {
        const float r = MorphMap::kDotRadius + MorphMap::kDotRingGap;
        const auto c = map_.getDotCentre(flashed_) + map_.getPosition().toFloat();
        g.setColour(synth::theme::themeOf(*this).colors.accent.withAlpha(light));
        g.drawEllipse(juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre(c), 2.0f);
    }
    paintLandingDots(g);
    registry_.paintMidi(g, *this, owner_.armedParamId(), owner_.armedSinceMs());
    registry_.paintAutomated(g, *this);
}

// ---- keyboard ----

// Add, the map's own stops (dots, ring, sliders), the knobs with the dot of each modulated one, the notes, close.
std::vector<juce::Component*> SnapshotsPanel::tabStops() {
    std::vector<juce::Component*> stops;
    if (add_.isEnabled()) // a full map or a missing plugin turns it off, and a control that is off takes no keys
        stops.push_back(&add_);
    if (mapFade_.isShown())
        for (auto* stop : map_.getWalkStops())
            stops.push_back(stop);
    const auto addKnob = [&](int axis) {
        if (!isKnobShown(axis))
            return;
        stops.push_back(knobs_[(size_t)axis].get());
        if (auto* dot = modDotButton(axis))
            stops.push_back(dot);
    };
    addKnob(0);
    addKnob(1);
    if (knobFade_->isShown())
        stops.push_back(&depth_);
    addKnob(2);
    if (notesFade_->isShown())
        for (auto* stop : notes_->getTabStops())
            stops.push_back(stop);
    stops.push_back(close_.get());
    return stops;
}

void SnapshotsPanel::focusMap() {
    if (!isShowing())
        return;
    if (!mapFade_.isShown())
        add_.grabKeyboardFocus();
    // The dot the knobs edit already: focus selects a dot, and another one would take the next knob turn from the
    // sound.
    else if (auto* edited = map_.getDotStop(owner_.snapshots().editTarget()); edited != nullptr)
        edited->grabKeyboardFocus();
    else if (const auto stops = map_.getWalkStops(); !stops.empty())
        stops.front()->grabKeyboardFocus();
    else
        map_.grabKeyboardFocus();
}

// A control that goes (a knob under one snapshot, the empty map, Add on a full one) may have held the keys: they move
// to the map, or to Add while there is none, and are never lost; the key row's go to the switch that hid it. `held` had
// them before the controls changed.
void SnapshotsPanel::rescueKeys(const juce::Component* held) {
    if (!isShowing())
        return;
    const auto stops = tabStops();
    const auto stays = [&](const juce::Component* focused) {
        if (mapFade_.isShown() && (focused == &map_ || map_.isParentOf(focused))) // its rename box too
            return true;
        return std::any_of(stops.begin(), stops.end(), [focused](const juce::Component* stop) {
            return stop == focused || stop->isParentOf(focused);
        });
    };
    if (!stays(juce::Component::getCurrentlyFocusedComponent()) || (held != nullptr && !stays(held))) {
        if (held != nullptr && notes_->isParentOf(held) &&
            std::find(stops.begin(), stops.end(), &notes_->getModeSwitch()) != stops.end())
            notes_->getModeSwitch().grabKeyboardFocus();
        else
            focusMap();
    }
}

bool SnapshotsPanel::keyPressed(const juce::KeyPress& key) {
    if (owner_.handleKey(key))
        return true;
    if (auto* focused = juce::Component::getCurrentlyFocusedComponent();
        focused != nullptr && isParentOf(focused) && owner_.openModMenu(key, *focused))
        return true;
    if (const auto forward = focusCycleDirection(key, owner_.shortcuts())) {
        const auto stops = tabStops();
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        int index = -1;
        for (int i = 0; i < (int)stops.size(); ++i)
            if (stops[(size_t)i] == focused || stops[(size_t)i]->isParentOf(focused))
                index = i;
        const int count = (int)stops.size();
        const int next = index < 0 ? (*forward ? 0 : count - 1) : (index + (*forward ? 1 : -1) + count) % count;
        stops[(size_t)next]->grabKeyboardFocus();
        return true;
    }
    // What nothing in the panel used would move, delete or open the selected card under it.
    const int code = key.getKeyCode();
    return code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey ||
           code == juce::KeyPress::downKey || code == juce::KeyPress::deleteKey ||
           code == juce::KeyPress::backspaceKey || code == juce::KeyPress::returnKey;
}

int SnapshotsPanel::axisOf(const juce::Component& component) const {
    for (int axis = 0; axis < kAxes; ++axis) {
        const auto* knob = knobs_[(size_t)axis].get();
        const auto* dot = dots_[(size_t)axis].get();
        if (knob == &component || knob->isParentOf(&component) || dot == &component)
            return axis;
    }
    return -1;
}

bool SnapshotsPanel::showContextMenuForKeyboardFocus() {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == nullptr)
        return false;
    if (focused == &depth_) {
        if (const auto* entry = registry_.find(&depth_))
            owner_.showParamMenu(dynamic_cast<juce::RangedAudioParameter*>(entry->param), depth_.getScreenBounds());
        return true;
    }
    const int axis = axisOf(*focused);
    if (axis < 0)
        return false;
    owner_.showParamMenu(params_[(size_t)axis], knobs_[(size_t)axis]->getScreenBounds());
    return true;
}

// A press on the panel itself keeps the keys in it; a right press on a knob opens that knob's menu.
void SnapshotsPanel::mouseDown(const juce::MouseEvent& e) {
    if (e.eventComponent == this) {
        focusMap();
        return;
    }
    if (!e.mods.isPopupMenu())
        return;
    if (e.eventComponent == &depth_) {
        if (const auto* entry = registry_.find(&depth_))
            owner_.showParamMenu(dynamic_cast<juce::RangedAudioParameter*>(entry->param), {});
        return;
    }
    if (const int axis = axisOf(*e.eventComponent); axis >= 0)
        owner_.showParamMenu(params_[(size_t)axis], {});
}

std::unique_ptr<juce::AccessibilityHandler> SnapshotsPanel::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

} // namespace synth::ui
