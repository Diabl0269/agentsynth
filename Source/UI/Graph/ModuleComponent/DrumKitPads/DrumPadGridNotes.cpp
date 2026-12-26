// DrumPadGridNotes.cpp -- the note each following pad sounds, at the top of its tile: accent when the song key moved
// it, muted when it did not. Notes fade in and out; a note that only changes pitch changes at once.
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kNoteFont = 10.5f;
constexpr int kNoteHeight = 14;
constexpr int kNoteTop = 4;
} // namespace

void DrumPadGrid::refreshNotes() {
    const auto key = songKey ? songKey() : std::nullopt;
    bool textChanged = false, targetChanged = false, appearing = false;
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        auto& note = notes_[(size_t)i];
        juce::String text;
        bool moved = false;
        if (key.has_value() && kit_.followsSongKey() && kit_.pad(i).followsKey) {
            if (const auto pitch = kit_.padPitch(i); pitch.pitched == synth::drums::Pitched::Yes) {
                const int sounding = kit_.soundingNote(i, key);
                text = synth::drums::noteName(sounding);
                moved = sounding != pitch.own;
            }
        }
        const float target = text.isEmpty() ? 0.0f : 1.0f;
        appearing = appearing || target > note.target;
        targetChanged = targetChanged || !juce::exactlyEqual(target, note.target);
        note.target = target;
        // A note on its way out keeps the last words it showed.
        if (text.isNotEmpty() && (text != note.text || moved != note.moved)) {
            note.text = text;
            note.moved = moved;
            textChanged = true;
        }
    }
    if (textChanged || targetChanged) // the screen reader's name for each pad carries its note
        for (int i = 0; i < synth::drums::kMaxPads; ++i)
            if (isPadVisible(i))
                padCell(i).setTitle(padTitle(i));
    if (targetChanged)
        startNoteFade(appearing);
    if (textChanged || targetChanged)
        repaint();
}

void DrumPadGrid::startNoteFade(bool appearing) {
    noteFade_.stop();
    if (!laidOut_ || getWidth() <= 0 || animationsOff() || !FadeVisibility::canAnimateIn(this)) {
        stepNotes(1.0f);
        return;
    }
    for (auto& note : notes_)
        note.from = note.alpha;
    const double ms = prefersReducedMotion() ? FadeVisibility::kReducedMs
                      : appearing            ? FadeVisibility::kFadeInMs
                                             : FadeVisibility::kFadeOutMs;
    noteFade_.start(
        updater_, ms, [](float t) { return t; }, [this](float t) { stepNotes(t); }, [this] { stepNotes(1.0f); });
}

void DrumPadGrid::stepNotes(float t) {
    for (auto& note : notes_)
        note.alpha = t >= 1.0f ? note.target : note.from + (note.target - note.from) * t;
    for (int i = 0; i < synth::drums::kMaxPads; ++i)
        padCell(i).repaint();
    repaint();
}

juce::String DrumPadGrid::noteShown(int index) const {
    const auto& note = notes_[(size_t)juce::jlimit(0, synth::drums::kMaxPads - 1, index)];
    return note.target > 0.0f ? note.text : juce::String();
}

bool DrumPadGrid::noteMoved(int index) const {
    return noteShown(index).isNotEmpty() && notes_[(size_t)juce::jlimit(0, synth::drums::kMaxPads - 1, index)].moved;
}

void DrumPadGrid::paintNote(juce::Graphics& g, int index, juce::Rectangle<int> area) const {
    const auto& note = notes_[(size_t)index];
    if (note.alpha <= 0.0f)
        return;
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto colour = note.moved ? c.accent : c.textMuted.interpolatedWith(c.textPrimary, 0.2f);
    g.setColour(colour.withMultipliedAlpha(note.alpha));
    g.setFont(synth::theme::AppLookAndFeel::uiSemiBoldFont(kNoteFont));
    g.drawText(note.text, area.withTrimmedTop(kNoteTop).withHeight(kNoteHeight), juce::Justification::centred, false);
}

} // namespace synth::ui
