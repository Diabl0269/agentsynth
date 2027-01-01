#include "FormulaPanel.h"
#include "FormulaPanelTable.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDrawing.h"
#include "UI/ModuleViews/ShapeEditor/ShapeSaveFlow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

using synth::shapes::DrawnFormula;
using wavetable::TableSketch;

namespace {

juce::String useLabel(FormulaTarget target) {
    switch (target) {
    case FormulaTarget::Lane:
        return "Use on lane";
    case FormulaTarget::Lfo:
        return "Use in the LFO";
    case FormulaTarget::Wavetable:
        return "Use as wavetable";
    }
    return "Use";
}

juce::String useTooltip(FormulaTarget target) {
    switch (target) {
    case FormulaTarget::Lane:
        return "Draw with this shape: it fills the selected range now, or the next box you drag on a lane (Return)";
    case FormulaTarget::Lfo:
        return "Replace the selected shape's curve with this one. One undo step (Return)";
    case FormulaTarget::Wavetable:
        return "Play this as the oscillator's wavetable. One undo step (Return)";
    }
    return {};
}

// A pen without a drag (Enter on the picture) draws one cycle over the full height.
ShapeDrawRange fullRange() {
    ShapeDrawRange range;
    range.lo = 0.0f;
    range.hi = 1.0f;
    range.cycles = 1;
    return range;
}

} // namespace

TableSketch typedSketch(const juce::String& text) {
    DrawnFormula shape;
    shape.type(text);
    return TableSketch(std::move(shape));
}

FormulaPanel::FormulaPanel(FormulaSetup setup)
    : setup_(std::move(setup))
    , sketch_(setup_.sketch)
    , snap_("Snap to grid", boxGlyphPath(BoxGlyph::magnet))
    , grow_("Grow", boxGlyphPath(BoxGlyph::grow))
    , pictureOwned_(std::make_unique<CurveEditorComponent>())
    , picture_(*pictureOwned_) {
    setComponentID("formulaPanel");
    setTitle("Draw or type");
    buildControls();
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    pens_.setTool(setup_.memory->tool);
    picture_.setDrawPen(setup_.memory->tool);
    picture_.getDrawGesture().setCycleWidth(setup_.memory->cycleWidth);
    applyGrid();
    applyFonts();
    setSize(kWidth, kHeight);
    show(From::elsewhere);
    field_.moveCaretToEnd();
}

FormulaPanel::~FormulaPanel() { size_.stop(); }

void FormulaPanel::buildControls() {
    title_.setFont(theme::AppLookAndFeel::uiSemiBoldFont(12.0f));
    place_.setFont(theme::AppLookAndFeel::uiFont(12.0f));
    hint_.setFont(theme::AppLookAndFeel::uiFont(10.0f));
    hint_.setComponentID("formulaHint");
    for (auto* label : {&title_, &place_, &hint_}) {
        label->setBorderSize({});
        label->setInterceptsMouseClicks(false, false);
        label->setAccessible(false); // the panel carries the title, the field the hint
        addAndMakeVisible(*label);
    }

    snapKey_.setAnchor(setup_.keysAnchor);
    snap_.setComponentID("formulaSnap");
    setButtonTooltip(snap_, snapKey_.tooltip("Points and strokes land on the grid; hold Shift to skip it"));
    snap_.onClick = [this] { setSnaps(!setup_.memory->snaps); };
    grow_.setComponentID("formulaGrow");
    setButtonTooltip(grow_, "Open the big editor");
    grow_.onClick = [this] { setGrown(!grown_); };
    grid_.setComponentID("formulaGrid");
    grid_.setTitle("Grid");
    grid_.setTriggeredByPopupMenuClicks(true);
    grid_.onClick = [this] { makeGridMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(grid_)); };
    setButtonTooltip(grid_, "How many cells the grid has, across and up");

    pens_.setKeysAnchor(setup_.keysAnchor);
    pens_.onPick = [this](ShapeTool tool) {
        setup_.memory->tool = tool;
        picture_.setDrawPen(tool);
        juce::AccessibilityHandler::postAnnouncement(tool ? juce::String(drawShapeName(*tool)) + " pen" : "Select tool",
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
    };

    picture_.setComponentID("formulaPicture");
    picture_.setTitle("Drawing");
    picture_.setTooltip("Drag to draw with the chosen tool. Right-click a point, or press C, for a corner or a smooth "
                        "point");
    picture_.setVisibleRangeOverride(1.0);
    picture_.setZeroSegmentPx(0.0f);
    picture_.setTimeLabelFormatter([](double) { return juce::String(); });
    picture_.setFillBaselineLevel(0.5f);
    picture_.setCornersEditable(true);
    picture_.setDrawBand(0.0f, 1.0f, 1);
    auto& gesture = picture_.getDrawGesture();
    gesture.setGridSetsCycles(false);
    gesture.onCycleWidthChanged = [memory = setup_.memory](double width) { memory->cycleWidth = width; };
    gesture.onNote = [this](const juce::String& note) { say(note); };
    picture_.onDrawRefused = [this](const juce::String& why) { say(why); };
    picture_.onInsertRefused = [this](const juce::String& why) { say(why); };
    picture_.onPenApply = [this] { return applyPenToSelection(); };
    picture_.onGestureEnd = [this] {
        const auto drawn = waveFromCurveModel(picture_.getModel());
        if (drawn == sketch_.shape().getPicture())
            return;
        history_.record(sketch_);
        sketch_.draw(drawn);
        show(From::picture);
    };

    field_.setComponentID("formulaField");
    field_.setTitle("Formula");
    field_.setTooltip("Maths with x: + - * / ^, brackets, sin cos tan abs sqrt exp log min max floor sign, and pi");
    field_.setSelectAllWhenFocused(false);
    field_.onTextChange = [this] { read(); };
    field_.onReturnKey = [this] { use(); };
    field_.leavesToOwner = [this](const juce::KeyPress& key) {
        return historyKeyFor(shortcutsReachableFrom(setup_.keysAnchor), key).has_value();
    };
    bubbleEscapeToParents(field_);

    examples_.setComponentID("formulaExamples");
    examples_.setButtonText(juce::String::fromUTF8("Examples \xe2\x96\xbe"));
    examples_.setTitle("Examples");
    setButtonTooltip(examples_, "Start from a ready-made formula");
    examples_.setTriggeredByPopupMenuClicks(true);
    examples_.onClick = [this] {
        makeExamplesMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(examples_));
    };
    save_.setComponentID("formulaSave");
    save_.setTitle("Save");
    save_.onClick = [this] { save(); };
    setButtonTooltip(save_, setup_.target == FormulaTarget::Wavetable
                                ? "Add the pictured wave to your saved shapes, for the LFO and other shape lists"
                                : "Add this curve to your saved shapes");
    cancel_.setComponentID("formulaCancel");
    cancel_.setTitle("Cancel");
    setButtonTooltip(cancel_, "Close without changing anything (Esc)");
    cancel_.onClick = [this] { closeHostingWindow(*this); };
    use_.setComponentID("formulaUse");
    use_.setButtonText(useLabel(setup_.target));
    use_.setTitle(use_.getButtonText());
    setButtonTooltip(use_, useTooltip(setup_.target));
    use_.onClick = [this] { use(); };

    int order = 1;
    for (juce::Component* c : std::initializer_list<juce::Component*>{&snap_, &grow_, &pens_, &grid_, &picture_,
                                                                      &field_, &examples_, &save_, &cancel_, &use_}) {
        c->setExplicitFocusOrder(10 * order++);
        if (c != &pens_)
            c->setWantsKeyboardFocus(true);
        addAndMakeVisible(*c);
    }
    for (auto* b : {&grid_, &examples_, &save_, &cancel_, &use_})
        b->getProperties().set(theme::AppLookAndFeel::kTextFontHeightProperty, 11);
    removeHiddenTabStops(field_);
}

juce::String FormulaPanel::restingHint() const {
    const auto& shape = sketch_.shape();
    if (!shape.isDrawn() && !field_.getText().containsNonWhitespaceChars())
        return "Draw on the picture, or type a formula";
    const bool table = setup_.target == FormulaTarget::Wavetable;
    if (!shape.isDrawn() && (!table || sketch_.wholeFormula().has_value()))
        return table ? "x is the wave, w is the position in the table (0 to 1)"
                     : "x runs from -1 to 1 across the shape";
    auto text = shape.isDrawn() ? shape.getMatchText() : juce::String("x runs from -1 to 1 across the wave");
    if (grown_ && table && sketch_.numFrames() > 1 && !sketch_.wholeFormula().has_value())
        text << ". This formula is for frame " << juce::String(sketch_.frame() + 1) << " only";
    return text;
}

// The field reports a change in a later message, so whoever needs the text now asks for it here first.
void FormulaPanel::read() {
    const auto text = field_.getFormula();
    if (text == sketch_.shape().getText())
        return;
    history_.record(sketch_, true);
    sketch_.type(text);
    show(From::field);
}

void FormulaPanel::edit(const std::function<void(TableSketch&)>& change) {
    read();
    auto before = sketch_;
    change(sketch_);
    if (before == sketch_)
        return;
    history_.record(before);
    show(From::elsewhere);
}

// Brings every part in step with the sketch. A mistake keeps the last good picture (the sketch does).
void FormulaPanel::show(From from) {
    note_.clear();
    const auto& shape = sketch_.shape();
    mistake_ = shape.getProblem().isNotEmpty();
    if (from != From::field && field_.getFormula() != shape.getText())
        field_.setFormula(shape.getText());
    if (!(waveFromCurveModel(picture_.getModel()) == shape.getPicture()))
        picture_.setModel(curveModelFromWave(shape.getPicture()), true);
    if (from == From::field)
        picture_.clearSelection(); // no point of a typed curve was picked
    hint_.setText(mistake_ ? shape.getProblem() : restingHint(), juce::dontSendNotification);
    field_.setDescription(hint_.getText());
    save_.setEnabled(sketch_.isUsable());
    use_.setEnabled(sketch_.isUsable());
    showTable();
    applyColours();
    fitField();
    repaint();
}

void FormulaPanel::say(const juce::String& note) {
    note_ = note;
    hint_.setText(note, juce::dontSendNotification);
    juce::AccessibilityHandler::postAnnouncement(note, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

// Enter on the picture with a pen: the pen's shape over the stretch between the selected points, or the full width.
bool FormulaPanel::applyPenToSelection() {
    const auto pen = picture_.getDrawPen();
    if (!pen.has_value())
        return false;
    if (*pen == DrawShape::Free || *pen == DrawShape::Steps) {
        say(juce::String(drawShapeName(*pen)) + " draws with the mouse: drag on the picture, or pick another tool");
        return true;
    }
    const auto& chosen = picture_.getSelectedIndices();
    double x0 = 0.0, x1 = 1.0;
    if (chosen.size() >= 2) {
        x0 = picture_.getModel().getNode(chosen.front()).x;
        x1 = picture_.getModel().getNode(chosen.back()).x;
    }
    const auto current = waveFromCurveModel(picture_.getModel());
    auto stroke = spanStroke(*pen, current, fullRange(), x0, x1);
    if (const auto width = picture_.getDrawGesture().getCycleWidth())
        stroke.cycleWidth = juce::jmin(*width, x1 - x0);
    const auto result = drawOnCurve(current, stroke);
    if (!result.changed)
        say(result.refusal.isNotEmpty() ? result.refusal : "Nothing to draw between those points");
    else
        edit([&](TableSketch& sketch) { sketch.draw(result.curve); });
    return true;
}

// Without snapping only the two centre lines stand.
void FormulaPanel::applyGrid() {
    const auto& memory = *setup_.memory;
    CurveEditorComponent::CurveGrid grid;
    grid.xDivisions = memory.snaps ? memory.gridAcross : 2;
    grid.yDivisions = memory.snaps ? memory.gridUp : 2;
    picture_.setGrid(grid);
    picture_.setSnapToGrid(memory.snaps);
    snap_.setToggleState(memory.snaps, juce::dontSendNotification);
    grid_.setButtonText("Grid " + juce::String(memory.gridAcross) + " x " + juce::String(memory.gridUp) +
                        juce::String::fromUTF8(" \xe2\x96\xbe"));
}

void FormulaPanel::setSnaps(bool snaps) {
    setup_.memory->snaps = snaps;
    applyGrid();
    say(WindowSnapKey::message(snaps));
}

juce::PopupMenu FormulaPanel::makeGridMenu() {
    juce::PopupMenu menu;
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    const auto& memory = *setup_.memory;
    menu.addItem("No grid", true, !memory.snaps, [safe] {
        if (safe != nullptr)
            safe->setSnaps(false);
    });
    menu.addSeparator();
    for (const auto [across, up] : {std::pair{4, 4}, {8, 8}, {12, 12}, {16, 8}, {16, 16}, {24, 12}, {32, 16}, {64, 32}})
        menu.addItem(juce::String(across) + " x " + juce::String(up), true,
                     memory.snaps && memory.gridAcross == across && memory.gridUp == up, [safe, across, up] {
                         if (safe == nullptr)
                             return;
                         safe->setup_.memory->gridAcross = across;
                         safe->setup_.memory->gridUp = up;
                         safe->setSnaps(true);
                     });
    return menu;
}

void FormulaPanel::stepHistory(HistoryKey step) {
    read();
    auto next = step == HistoryKey::undo ? history_.undo(sketch_) : history_.redo(sketch_);
    if (!next.has_value())
        return;
    sketch_ = std::move(*next);
    show(From::elsewhere);
    field_.moveCaretToEnd();
    say(step == HistoryKey::undo ? "Undone" : "Redone");
}

void FormulaPanel::setText(const juce::String& text) {
    field_.setFormula(text);
    field_.moveCaretToEnd();
    read();
}

void FormulaPanel::use() {
    read();
    if (!sketch_.isUsable()) {
        juce::AccessibilityHandler::postAnnouncement(hint_.getText(),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
        return;
    }
    // Using can rebuild the opener, so nothing of this panel is read after the call but through the pointer.
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    const auto sketch = sketch_;
    setup_.memory->lastUsed = sketch;
    if (const auto onUse = setup_.onUse)
        onUse(sketch);
    if (safe != nullptr)
        closeHostingWindow(*this);
}

void FormulaPanel::save() {
    read();
    if (sketch_.isUsable())
        saveShapeAskingForName(synth::shapes::ShapeKind::Lfo, "My shape", sketch_.shape().getWave());
}

juce::PopupMenu FormulaPanel::makeExamplesMenu() {
    juce::PopupMenu menu;
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    for (const auto& example : formulaExamples(setup_.target)) {
        juce::PopupMenu::Item item(example.name);
        item.shortcutKeyDescription = example.text;
        item.action = [safe, text = juce::String(example.text)] {
            if (safe == nullptr)
                return;
            safe->setText(text);
            safe->field_.grabKeyboardFocus();
        };
        menu.addItem(std::move(item));
    }
    return menu;
}

// Undo and redo are the box's while it has a history of its own, else the app's.
bool FormulaPanel::keyPressed(const juce::KeyPress& key) {
    if (const auto step = historyKeyFor(shortcutsReachableFrom(setup_.keysAnchor), key)) {
        read();
        if (history_.isEmpty())
            return false;
        stepHistory(*step);
        return true;
    }
    if (key == juce::KeyPress::returnKey) {
        use();
        return true;
    }
    if (picture_.isDrawing())
        return false;
    if (picture_.hasKeyboardFocus(true) && isMenuKeyFrom(setup_.keysAnchor, key))
        return picture_.showPointMenuForKeyboard();
    if (pens_.pickFromKey(key))
        return true;
    if (!field_.hasKeyboardFocus(true) && snapKey_.matches(key)) {
        setSnaps(!setup_.memory->snaps);
        return true;
    }
    return false;
}

void FormulaPanel::applyColours() {
    const auto& c = theme::themeOf(*this).colors;
    title_.setColour(juce::Label::textColourId, c.textPrimary);
    place_.setColour(juce::Label::textColourId, c.textMuted);
    hint_.setColour(juce::Label::textColourId, mistake_ ? c.error : c.textMuted);
    field_.setColour(juce::TextEditor::backgroundColourId, c.bg0);
    field_.setColour(juce::TextEditor::outlineColourId, c.border);
    field_.setTextColour(c.textPrimary);
    for (const auto id : {juce::TextButton::buttonColourId, juce::TextButton::buttonOnColourId})
        use_.setColour(id, c.accent);
    for (const auto id : {juce::TextButton::textColourOffId, juce::TextButton::textColourOnId})
        use_.setColour(id, c.bg0);
}

void FormulaPanel::applyFonts() {
    field_.setTextFont(juce::FontOptions(theme::themeOf(*this).type.monoFamily, 11.0f, juce::Font::plain));
}

void FormulaPanel::lookAndFeelChanged() {
    applyFonts();
    applyColours();
    fitField();
}

void FormulaPanel::paint(juce::Graphics& g) { g.fillAll(theme::themeOf(*this).colors.surface); }

// The field's own outline is the accent while it has the keys; on a mistake it turns red.
void FormulaPanel::paintOverChildren(juce::Graphics& g) {
    if (!mistake_)
        return;
    const auto& theme = theme::themeOf(*this);
    g.setColour(theme.colors.error);
    g.drawRoundedRectangle(field_.getBounds().toFloat().reduced(0.75f), theme.metrics.pillRadius, 1.5f);
}

} // namespace synth::ui
