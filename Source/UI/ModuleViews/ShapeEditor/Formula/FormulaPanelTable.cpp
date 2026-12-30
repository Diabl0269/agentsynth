// FormulaPanelTable.cpp -- the grown box for a wavetable: its frames, what lies between them, Tidy up, the harmonics
// and loading a sound.
#include "FormulaPanelTable.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"
#include <utility>

namespace synth::ui {

using wavetable::DrawnTable;
using wavetable::TableSketch;
using wavetable::Tidy;

namespace {

constexpr int kRowHeight = 24;

struct TidyRow {
    Tidy tidy;
    BoxGlyph glyph;
    const char* name;
    const char* tip;
};
constexpr TidyRow kTidyRows[] = {
    {Tidy::fullHeight, BoxGlyph::fullHeight, "Full height", "Make the wave as tall as it can be"},
    {Tidy::centre, BoxGlyph::centre, "Centre", "Move the wave so it is as far above the middle as below"},
    {Tidy::joinEnds, BoxGlyph::joinEnds, "Join the ends",
     "Bring the start and the end to the same height, so the "
     "wave repeats without a click"},
    {Tidy::reverse, BoxGlyph::reverse, "Reverse", "Turn the wave back to front"},
    {Tidy::flip, BoxGlyph::flip, "Turn upside down", "Swap up and down"},
};

} // namespace

bool FormulaPanel::staysWhileAppIsBehind() const { return grown_ && setup_.target == FormulaTarget::Wavetable; }

void FormulaPanel::buildTable() {
    if (table_ != nullptr)
        return;
    table_ = std::make_unique<TableParts>();
    auto& parts = *table_;
    for (auto* label : {&parts.betweenLabel, &parts.tidyLabel, &parts.changeLabel, &parts.harmonicsLabel}) {
        label->setFont(theme::AppLookAndFeel::uiFont(11.0f));
        label->setBorderSize({});
        label->setInterceptsMouseClicks(false, false);
        label->setAccessible(false); // the control beside it has the name
        addAndMakeVisible(*label);
    }
    addAndMakeVisible(parts.stack);

    parts.between.setComponentID("formulaBetween");
    parts.between.setTooltip("What you hear between two frames: a fade from one to the next, or each harmonic moving "
                             "to its new level and phase");
    parts.between.onChange = [this](int index) {
        edit([index](TableSketch& sketch) {
            sketch.setBetween(index == 1 ? DrawnTable::Between::harmonics : DrawnTable::Between::fade);
        });
    };
    parts.change.setComponentID("formulaChange");
    parts.change.setTooltip("What a stroke, a formula, a harmonic or Tidy up changes");
    parts.change.onChange = [this](int index) { sketch_.setChangesAll(index == 1); };
    parts.levelOrPhase.setComponentID("formulaLevelOrPhase");
    parts.levelOrPhase.setTooltip("Show how strong each harmonic is, or where in its cycle it starts");
    parts.levelOrPhase.onChange = [this](int index) { table_->harmonics.setShowsPhase(index == 1); };
    parts.levelOrPhase.setSelectedIndex(0, juce::dontSendNotification);
    for (auto* choice : {&parts.between, &parts.change, &parts.levelOrPhase})
        choice->setGlidesSelection(true);

    parts.frames.onSelect = [this](int frame) {
        read();
        sketch_.select(frame);
        show(From::elsewhere);
    };
    parts.frames.onMove = [this](int from, int to) {
        edit([=](TableSketch& sketch) { sketch.moveFrameTo(from, to); });
    };
    parts.frames.onDuplicate = [this] {
        const int before = sketch_.numFrames();
        edit([](TableSketch& sketch) { sketch.duplicateFrame(); });
        if (sketch_.numFrames() == before)
            say("A table holds " + juce::String(DrawnTable::kMaxFrames) + " frames at most");
    };
    parts.frames.onRemove = [this] {
        const int before = sketch_.numFrames();
        edit([](TableSketch& sketch) { sketch.removeFrame(); });
        if (sketch_.numFrames() == before)
            say("A table needs one frame");
    };
    parts.frames.onDropSound = [this](const juce::File& file) { readSoundInto(file, false); };

    for (const auto& row : kTidyRows) {
        auto button = std::make_unique<BoxIconButton>(row.name, boxGlyphPath(row.glyph));
        button->setShowsName(true);
        button->setComponentID("formulaTidy" + juce::String(row.name).removeCharacters(" "));
        setButtonTooltip(*button, row.tip);
        button->onClick = [this, tidy = row.tidy] { edit([tidy](TableSketch& sketch) { sketch.tidy(tidy); }); };
        parts.tidy.push_back(std::move(button));
    }

    // A drag over the bars is one step of the history. The wave follows it, on this frame alone; the other frames and
    // the formula come once it is over. Every move starts from the wave as it was, so the way there leaves no trace.
    parts.harmonics.onGestureStart = [this] {
        read();
        table_->beforeBars = sketch_;
        table_->movedBars.clear();
    };
    parts.harmonics.onChange = [this](int index, wavetable::Harmonic harmonic) {
        if (!table_->beforeBars.has_value())
            return;
        table_->movedBars[index] = harmonic;
        const auto wave = wavetable::withHarmonics(table_->beforeBars->shownFrame()->cycle(), table_->movedBars);
        picture_.setModel(curveModelFromWave(wavetable::DrawnFrame::fromCycle(wave)->wave()), false);
    };
    parts.harmonics.onGestureEnd = [this] {
        if (!std::exchange(table_->beforeBars, std::nullopt).has_value())
            return;
        edit([this](TableSketch& sketch) { sketch.setHarmonics(table_->movedBars); });
        show(From::elsewhere);
    };

    parts.load.setComponentID("formulaLoadSound");
    parts.load.setTitle("Load a sound");
    parts.load.getProperties().set(theme::AppLookAndFeel::kTextFontHeightProperty, 11);
    setButtonTooltip(parts.load, "Turn a sound file into the frames of this table");
    parts.load.onClick = [this] { loadSound(); };

    const auto stop = [this](juce::Component& part, int order) {
        part.setExplicitFocusOrder(order);
        part.setWantsKeyboardFocus(true);
        addAndMakeVisible(part);
    };
    // Tab goes down the left column, then down the right one, in step with FormulaPanel::buildControls' tens.
    stop(parts.between, 21);
    for (int i = 0; i < (int)parts.tidy.size(); ++i)
        stop(*parts.tidy[(size_t)i], 22 + i);
    stop(parts.frames, 28);
    stop(parts.change, 45);
    stop(parts.levelOrPhase, 51);
    stop(parts.harmonics, 52);
    stop(parts.load, 71);
}

void FormulaPanel::showTable() {
    place_.setText(setup_.place, juce::dontSendNotification);
    if (setup_.target != FormulaTarget::Wavetable)
        return;
    place_.setText("Wavetable, frame " + juce::String(sketch_.frame() + 1) + " of " + juce::String(sketch_.numFrames()),
                   juce::dontSendNotification);
    if (table_ == nullptr)
        return;
    const auto& c = theme::themeOf(*this).colors;
    for (auto* label : {&table_->betweenLabel, &table_->tidyLabel, &table_->changeLabel, &table_->harmonicsLabel})
        label->setColour(juce::Label::textColourId, c.textMuted);
    const auto& table = sketch_.table();
    table_->stack.setFrames(table.frames, sketch_.frame());
    table_->frames.setFrames(table.frames, sketch_.frame());
    table_->between.setSelectedIndex(table.between == DrawnTable::Between::harmonics ? 1 : 0,
                                     juce::dontSendNotification);
    table_->change.setSelectedIndex(sketch_.changesAll() ? 1 : 0, juce::dontSendNotification);
    table_->harmonics.setHarmonics(sketch_.harmonics());
}

void FormulaPanel::placeTable(std::vector<Slot>& slots, juce::Rectangle<int> left, juce::Rectangle<int>& right) {
    const auto add = [&slots](juce::Component& part, juce::Rectangle<int> bounds) {
        slots.push_back({&part, bounds, bounds, true});
    };
    auto& parts = *table_;
    for (auto row = parts.tidy.rbegin(); row != parts.tidy.rend(); ++row)
        add(**row, left.removeFromBottom(kRowHeight));
    add(parts.tidyLabel, left.removeFromBottom(18));
    left.removeFromBottom(8);
    add(parts.between, left.removeFromBottom(kRowHeight));
    left.removeFromBottom(4);
    add(parts.betweenLabel, left.removeFromBottom(16));
    left.removeFromBottom(8);
    add(parts.stack, left);
    add(parts.frames, right.removeFromTop(FrameStrip::kHeight));
    right.removeFromTop(8);
}

void FormulaPanel::loadSound() {
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    table_->chooser =
        std::make_unique<juce::FileChooser>("Load a sound", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    table_->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                 [safe](const juce::FileChooser& chooser) {
                                     if (safe != nullptr && chooser.getResult() != juce::File())
                                         safe->readSoundInto(chooser.getResult(), true);
                                 });
}

// Reading and cutting a long file takes a while, so a worker does it; the box may be gone when it is done.
void FormulaPanel::readSoundInto(const juce::File& file, bool replacesAll) {
    if (!setup_.readSound)
        return;
    say("Reading " + file.getFileName());
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    juce::Thread::launch([safe, file, replacesAll, readSound = setup_.readSound] {
        const auto made = readSound(file);
        juce::MessageManager::callAsync([safe, file, replacesAll, made] {
            if (safe == nullptr)
                return;
            if (made == nullptr) {
                safe->say("Could not read " + file.getFileName());
                return;
            }
            const auto frames = DrawnTable::fromTable(*made, -1);
            safe->edit([&](TableSketch& sketch) {
                if (replacesAll)
                    sketch.setTable(frames);
                else
                    sketch.addFrames(frames.frames);
            });
            safe->say(juce::String((int)frames.frames.size()) + " frames from " + file.getFileName());
        });
    });
}

} // namespace synth::ui
