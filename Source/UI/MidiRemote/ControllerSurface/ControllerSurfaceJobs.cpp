// ControllerSurfaceJobs.cpp (docs/control/midi-remote-launch-control-xl3.md#in-the-controllers-panel): the controls of
// a device that runs by itself. Their jobs change under the user's hands (a mode, a page, the next channel), so the
// cells are kept and only what they say moves: labels and row names cross-fade together, knobs and faders glide. Under
// Reduce Motion the values land at once and only the fade runs.

#include "ControllerSurfaceComponent.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include <algorithm>

namespace synth::ui {

namespace {

constexpr double kLabelFadeMs = 160.0;
constexpr double kValueGlideMs = 160.0;
constexpr int kRowNameGap = 10;
constexpr int kRowNameWidth = 170;

bool sameControl(const synth::Control& a, const synth::Control& b) {
    return a.id == b.id && a.name == b.name && a.kind == b.kind && a.message == b.message && a.encoding == b.encoding &&
           a.buttonMode == b.buttonMode && a.focusBank == b.focusBank && a.layout.col == b.layout.col &&
           a.layout.row == b.layout.row;
}

} // namespace

bool ControllerSurfaceComponent::jobMotionRuns() const {
    return (isShowing() || jobMotionOffScreen_) && !animationsOff();
}

// Only for controls with jobs, and only when the controls themselves are the very same: anything else is a rebuild.
// A selected cell survives, and so does the press the user is in the middle of.
bool ControllerSurfaceComponent::updateJobsInPlace(const juce::String& profileId,
                                                   const std::vector<CellModel>& models) {
    if (profileId != profileId_ || models.empty() || (int)models.size() != cells_.size())
        return false;
    bool anyJob = false;
    for (int i = 0; i < cells_.size(); ++i) {
        const auto& model = models[(size_t)i];
        if (!sameControl(cells_[i]->getControl(), model.control))
            return false;
        anyJob = anyJob || model.look || cells_[i]->getLook();
    }
    if (!anyJob)
        return false;

    const bool animate = jobMotionRuns();
    bool fades = false;
    bool glides = false;
    for (int i = 0; i < cells_.size(); ++i) {
        const auto& model = models[(size_t)i];
        fades = cells_[i]->setJob(model.assignmentLabel, model.isWarning, model.isMapped, model.look, animate) || fades;
        glides =
            cells_[i]->setJobValue(model.initialValue, model.valueText, animate && !prefersReducedMotion()) || glides;
    }
    if (fades && animate)
        startLabelFade();
    if (glides)
        startValueGlide();
    return true;
}

void ControllerSurfaceComponent::setJobValue(const juce::String& controlId, float value,
                                             const juce::String& valueText) {
    if (auto* cell = findMutableCell(controlId))
        if (cell->setJobValue(value, valueText, jobMotionRuns() && !prefersReducedMotion()))
            startValueGlide();
}

void ControllerSurfaceComponent::startLabelFade() {
    for (auto* cell : cells_)
        cell->beginLabelFade();
    rowNamesMixFrom_ = rowNamesMix_;
    const auto step = [this](float t) {
        for (auto* cell : cells_)
            cell->stepLabelFade(t);
        if (rowNamesMix_ < 1.0f) {
            rowNamesMix_ = t >= 1.0f ? 1.0f : rowNamesMixFrom_ + t * (1.0f - rowNamesMixFrom_);
            repaintRowNames();
        }
    };
    labelFade_.start(
        followVblank_, motionMs(kLabelFadeMs, FadeVisibility::kReducedMs), [](float t) { return t; }, step,
        [step] { step(1.0f); });
}

void ControllerSurfaceComponent::startValueGlide() {
    for (auto* cell : cells_)
        cell->beginValueGlide();
    const auto step = [this](float t) {
        for (auto* cell : cells_)
            cell->stepValueGlide(t);
    };
    valueGlide_.start(followVblank_, kValueGlideMs, easeOutCubic, step, [step] { step(1.0f); });
}

void ControllerSurfaceComponent::stepJobMotionForTest(double ms) {
    labelFade_.stepForTest(ms);
    valueGlide_.stepForTest(ms);
}

void ControllerSurfaceComponent::setRowNames(std::vector<RowName> rows) {
    for (auto& row : rows) {
        juce::Rectangle<int> controls;
        bool sideBySide = !row.controlIds.empty();
        for (const auto& id : row.controlIds) {
            const auto* cell = findCellForTest(id);
            if (cell == nullptr || (!controls.isEmpty() && cell->getY() != controls.getY())) {
                sideBySide = false;
                break;
            }
            controls = controls.isEmpty() ? cell->getBounds() : controls.getUnion(cell->getBounds());
        }
        const auto area = controls.withX(controls.getRight() + kRowNameGap).withWidth(kRowNameWidth);
        const bool free = std::none_of(cells_.begin(), cells_.end(),
                                       [&](const auto* cell) { return cell->getBounds().intersects(area); });
        row.area = sideBySide && free ? area : juce::Rectangle<int>();
    }
    if (rows == rowNames_)
        return;
    repaintRowNames();
    const bool animate = jobMotionRuns() && !rowNames_.empty();
    if (rowNamesMix_ >= 0.5f)
        leavingRowNames_ = std::move(rowNames_);
    rowNames_ = std::move(rows);
    rowNamesMix_ = animate ? 0.0f : 1.0f;
    repaintRowNames();
    if (animate)
        startLabelFade();
}

void ControllerSurfaceComponent::repaintRowNames() {
    for (const auto* rows : {&leavingRowNames_, &rowNames_})
        for (const auto& row : *rows)
            content_.repaint(row.area);
}

void ControllerSurfaceComponent::paintRowNames(juce::Graphics& g) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto drawRow = [&](const RowName& row, float alpha) {
        if (row.area.isEmpty() || alpha <= 0.0f)
            return;
        auto lines = row.area.withSizeKeepingCentre(row.area.getWidth(), 30);
        g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText(row.name, row.place.isEmpty() ? lines : lines.removeFromTop(16), juce::Justification::centredLeft);
        g.setColour(colors.textMuted.withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.drawText(row.place, lines, juce::Justification::centredLeft);
    };
    // A row that reads the same before and after stays put instead of dipping through the fade.
    for (const auto& row : rowNames_) {
        const bool stays = std::find(leavingRowNames_.begin(), leavingRowNames_.end(), row) != leavingRowNames_.end();
        drawRow(row, stays ? 1.0f : rowNamesMix_);
    }
    if (rowNamesMix_ < 1.0f)
        for (const auto& row : leavingRowNames_)
            if (std::find(rowNames_.begin(), rowNames_.end(), row) == rowNames_.end())
                drawRow(row, 1.0f - rowNamesMix_);
}

} // namespace synth::ui
