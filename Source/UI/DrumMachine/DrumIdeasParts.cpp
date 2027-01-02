// DrumIdeasParts: the starter chip, the take picture, the audition and the Up/Down keys of the Ideas popover.

#include "DrumIdeasParts.h"
#include "DrumLanes.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kLabelFont = 12.5f;
constexpr int kMaxMiniSteps = 64;
constexpr float kLitWashAlpha = 0.2f;
} // namespace

bool DrumIdeasKeys::keyPressed(const juce::KeyPress& key, juce::Component* origin) {
    if (origin == nullptr || key.getModifiers().isAnyModifierKeyDown())
        return false;
    const bool up = key.isKeyCode(juce::KeyPress::upKey);
    if (!up && !key.isKeyCode(juce::KeyPress::downKey))
        return false;
    lastStep_ = neighbourStop(root_, origin, up ? -1 : 1);
    if (lastStep_ != nullptr)
        lastStep_->grabKeyboardFocus();
    return true;
}

//==============================================================================
DrumStarterChip::DrumStarterChip(const juce::String& name)
    : juce::TextButton(name)
    , baseTitle_(name + " starter") {
    setTitle(baseTitle_);
    setToggleable(true); // the screen reader hears a toggle; a press never turns it off (clicking does not toggle)
}

void DrumStarterChip::setSelected(bool selected) {
    setToggleState(selected, juce::dontSendNotification);
    setTitle(selected ? baseTitle_ + ", selected" : baseTitle_);
}

// Off it is the plain button; lit it takes a 20% accent wash, an accent border and semibold text, all eased by the
// shared button ease (which follows Reduce Motion).
void DrumStarterChip::paintButton(juce::Graphics& g, bool over, bool down) {
    const auto& theme = theme::themeOf(*this);
    const auto& c = theme.colors;
    const float radius = theme.metrics.pillRadius;
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    const auto amounts = ButtonStateEase::update(*this, over && isEnabled(), down && isEnabled());
    const auto fill = ButtonStateEase::blend(amounts, [&](bool on, bool hot, bool pressed) {
        auto base = findColour(juce::TextButton::buttonColourId);
        if (on)
            base = base.overlaidWith(c.accent.withAlpha(kLitWashAlpha));
        return pressed ? base.darker(0.2f) : (hot ? base.brighter(0.12f) : base);
    });
    g.setColour(fill);
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(ButtonStateEase::mix(theme::controlEdge(c, findColour(juce::TextButton::buttonColourId)), c.accent,
                                     amounts.on));
    g.drawRoundedRectangle(bounds, radius, theme.metrics.borderWidth);
    const auto font = getLookAndFeel().getTextButtonFont(*this, getHeight());
    g.setFont(getToggleState() ? theme::AppLookAndFeel::uiSemiBoldFont(font.getHeight()) : font);
    g.setColour(ButtonStateEase::mix(findColour(juce::TextButton::textColourOffId), c.textPrimary, amounts.on));
    g.drawFittedText(getButtonText(), getLocalBounds().reduced(4, 0), juce::Justification::centred, 1);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, radius);
}

//==============================================================================
DrumMiniGrid::DrumMiniGrid()
    : SpaceClaimingButton<juce::Button>(juce::String()) {
    setClickingTogglesState(false);
    setWantsKeyboardFocus(true);
}

void DrumMiniGrid::setNotes(std::vector<synth::MidiNote> notes, const drumideas::Grid& grid) {
    notes_ = std::move(notes);
    grid_ = grid;
    repaint();
}

void DrumMiniGrid::setPlaying(bool playing) {
    playing_ = playing;
    playhead_ = 0.0f;
    repaint();
}

void DrumMiniGrid::setPlayhead(float fraction) {
    playhead_ = juce::jlimit(0.0f, 1.0f, fraction);
    repaint();
}

// A row per drum of the default kit, a cell per step (at most the first 64): the picture of the take, not an editor.
void DrumMiniGrid::paintButton(juce::Graphics& g, bool over, bool) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto area = getLocalBounds().toFloat();
    g.setColour(theme.colors.surface);
    g.fillRoundedRectangle(area, theme.metrics.cornerRadiusSmall);
    const auto& lanes = defaultDrumLanes();
    const auto cells = grid_.cellGrid();
    const int steps = std::min(kMaxMiniSteps, cells.count());
    const double shownBeats = cells.start(steps);
    const auto inner = area.reduced(3.0f);
    const auto widthOf = [&](double beats) { return static_cast<float>(beats / shownBeats) * inner.getWidth(); };
    const float cellH = inner.getHeight() / static_cast<float>(lanes.size());
    for (const auto& note : notes_) {
        const auto it =
            std::find_if(lanes.begin(), lanes.end(), [&note](const auto& l) { return l.pitch == note.pitch; });
        const int step = cells.cellOf(note.startBeat);
        if (it == lanes.end() || step < 0 || step >= steps)
            continue;
        const int row = static_cast<int>(it - lanes.begin());
        g.setColour(it->colour.withAlpha(0.35f + 0.65f * static_cast<float>(note.velocity) / 127.0f));
        g.fillRect(juce::Rectangle<float>(inner.getX() + widthOf(cells.start(step)), inner.getY() + row * cellH,
                                          std::max(1.0f, widthOf(cells.length(step)) - 0.5f),
                                          std::max(1.0f, cellH - 0.5f)));
    }
    if (notes_.empty()) {
        g.setColour(theme.colors.textMuted);
        g.setFont(theme::AppLookAndFeel::uiFont(kLabelFont));
        g.drawText(emptyText_, getLocalBounds(), juce::Justification::centred, true);
    }
    if (playing_) {
        // The line runs over the steps the picture shows, so it stays on the hit that is sounding.
        const float at = playhead_ * static_cast<float>(grid_.lengthBeats / shownBeats);
        if (at <= 1.0f) {
            g.setColour(theme.colors.textPrimary);
            g.fillRect(inner.getX() + at * (inner.getWidth() - 1.0f), inner.getY(), 1.0f, inner.getHeight());
        }
    }
    g.setColour(playing_ || over ? theme.colors.accent : theme::controlEdge(theme.colors, theme.colors.surface));
    g.drawRoundedRectangle(area.reduced(0.5f), theme.metrics.cornerRadiusSmall, playing_ ? 1.5f : 1.0f);
    if (hasKeyboardFocus(false))
        paintFocusRing(g, area, *this, theme.metrics.cornerRadiusSmall);
}

//==============================================================================
void DrumTakeAudition::start(const std::vector<synth::MidiNote>& notes, double lengthBeats, double secondsPerBeat) {
    stop();
    notes_ = notes;
    std::stable_sort(notes_.begin(), notes_.end(),
                     [](const auto& a, const auto& b) { return a.startBeat < b.startBeat; });
    spb_ = secondsPerBeat > 0.0 ? secondsPerBeat : 0.5;
    totalSeconds_ = lengthBeats * spb_;
    next_ = 0;
    startedMs_ = juce::Time::getMillisecondCounterHiRes();
    advanceTo(0.0);
    if (totalSeconds_ > 0.0 && isTimerRunning() == false)
        startTimer(kTickMs);
}

void DrumTakeAudition::stop() {
    const bool was = isTimerRunning();
    stopTimer();
    next_ = notes_.size();
    if (was && onFinished)
        onFinished();
}

void DrumTakeAudition::advanceTo(double elapsedSeconds) {
    while (next_ < notes_.size() && notes_[next_].startBeat * spb_ <= elapsedSeconds + 1.0e-9) {
        if (onHit)
            onHit(notes_[next_].pitch, notes_[next_].velocity);
        ++next_;
    }
    if (onProgress && totalSeconds_ > 0.0)
        onProgress(static_cast<float>(juce::jmin(1.0, elapsedSeconds / totalSeconds_)));
}

void DrumTakeAudition::timerCallback() {
    const double elapsed = (juce::Time::getMillisecondCounterHiRes() - startedMs_) / 1000.0;
    advanceTo(elapsed);
    if (elapsed >= totalSeconds_)
        stop(); // one pass, then silence
}

} // namespace synth::ui
