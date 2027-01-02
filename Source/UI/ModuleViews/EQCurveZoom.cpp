// EQCurveZoom.cpp -- an EQCurveComponent that shows a part of the frequency axis (the EQ window's; the card's leaves
// Cmd+wheel and the pinch to the canvas). PointZoomView moves the view, axisArea() is the whole axis as that view draws
// it, and every x conversion and painter of the curve works on it. The curve is declared in EQCurveComponent.h.

#include "EQCurveComponent.h"
#include "EQCurveHoldState.h"
#include "FrequencyFineGrid.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Layout/PointerState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

using synth::ui::FrequencyGrid;
using synth::ui::PointViewZoom;
using synth::ui::PointZoomKey;
using synth::ui::PointZoomView;

void EQCurveComponent::setZoomEnabled(bool enabled) {
    if (zoom_ == nullptr) {
        if (!enabled)
            return;
        zoom_ = std::make_unique<PointZoomView>(
            *this,
            [this] {
                const auto plot = plotArea();
                return PointZoomView::Axis{plot.getX(), plot.getWidth()};
            },
            [this](const PointViewZoom&) { viewChanged(); });
    }
    zoom_->setEnabled(enabled);
}

bool EQCurveComponent::isZoomed() const { return zoom_ != nullptr && !zoom_->view().isFit(); }

juce::Rectangle<float> EQCurveComponent::axisArea() const {
    const auto plot = plotArea();
    if (!isZoomed())
        return plot;
    const auto& view = zoom_->view();
    const double width = (double)plot.getWidth() / view.span;
    return plot.withX((float)((double)plot.getX() - view.start * width)).withWidth((float)width);
}

bool EQCurveComponent::pressHoldsTheView() const { return dragBand >= 0 || hold_->box.isActive(); }

// Only a held box keeps a pixel place; the dots, their glides and the hover are asked of the mapping each time.
void EQCurveComponent::viewChanged() {
    const auto axis = axisArea();
    hold_->box.setAnchor(
        {juce::roundToInt(axis.getX() + (float)boxPressPlace_ * axis.getWidth()), hold_->box.anchor().y});
    if (hoveredBand >= 0 && !pressHoldsTheView() && hitTestBand(synth::ui::pointerIn(*this).toFloat()) != hoveredBand) {
        hoveredBand = -1; // the dot slid away from under the pointer
        setMouseCursor(juce::MouseCursor::NormalCursor);
        syncReadouts();
    }
    if (onViewMoved)
        onViewMoved();
    repaint();
}

// Cmd+wheel never changes a Q: in a window it zooms, on a card the canvas behind takes it.
bool EQCurveComponent::zoomFromWheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (zoom_ != nullptr && zoom_->isEnabled())
        return pressHoldsTheView() || zoom_->wheel(e, wheel);
    if (!e.mods.isCommandDown() && !e.mods.isCtrlDown())
        return false;
    juce::Component::mouseWheelMove(e, wheel);
    return true;
}

void EQCurveComponent::mouseMagnify(const juce::MouseEvent& e, float scaleFactor) {
    if (zoom_ == nullptr || !zoom_->isEnabled())
        juce::Component::mouseMagnify(e, scaleFactor);
    else if (!pressHoldsTheView())
        zoom_->magnify(e, scaleFactor);
}

bool EQCurveComponent::zoomKeyPressed(const juce::KeyPress& key) {
    if (zoom_ == nullptr || !zoom_->isEnabled())
        return false;
    const auto action = synth::ui::pointZoomKeyFor(shortcuts_, key);
    if (!action.has_value())
        return false;
    if (pressHoldsTheView())
        return true;
    if (*action == PointZoomKey::fit) {
        zoom_->fit();
        return true;
    }
    const auto& view = zoom_->target();
    double anchor = view.start + view.span * 0.5;
    if (selectedBand >= 0 && lastBands[(size_t)selectedBand].enabled) { // the band the keys act on stays put
        const double place = FrequencyGrid::freqToX(lastBands[(size_t)selectedBand].freqHz, 1.0f);
        if (place >= view.start && place <= view.end())
            anchor = place;
    }
    zoom_->zoomBy(*action == PointZoomKey::in ? PointZoomView::kKeyFactor : 1.0 / PointZoomView::kKeyFactor, anchor);
    return true;
}

void EQCurveComponent::revealBand(int band, bool glide) {
    if (isZoomed() && band >= 0 && lastBands[(size_t)band].enabled && !pressHoldsTheView())
        zoom_->reveal(FrequencyGrid::freqToX(lastBands[(size_t)band].freqHz, 1.0f), glide);
}

// After an undo or redo: to a changed band, unless one of them shows already.
void EQCurveComponent::revealRestored(const ParametricEQModule::BandSnapshots& before) {
    if (!isZoomed())
        return;
    int hidden = -1;
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b) {
        const auto &was = before[(size_t)b], &now = lastBands[(size_t)b];
        if (!now.enabled || (was.enabled && was.freqHz == now.freqHz && was.gainDb == now.gainDb && was.q == now.q))
            continue;
        const auto& view = zoom_->view();
        const double place = FrequencyGrid::freqToX(now.freqHz, 1.0f);
        if (place >= view.start && place <= view.end())
            return;
        hidden = hidden < 0 ? b : hidden;
    }
    revealBand(hidden);
}

// Past the plot's side a dragged dot stays at the edge, and the scrolling view brings more of the axis to it.
juce::Point<float> EQCurveComponent::heldInView(juce::Point<float> point) const {
    const auto plot = plotArea();
    return isZoomed() ? point.withX(juce::jlimit(plot.getX(), plot.getRight(), point.x)) : point;
}

void EQCurveComponent::scrollAtEdge(const juce::MouseEvent& e) {
    if (zoom_ != nullptr)
        zoom_->dragAt(e.position.x, e.mouseDownPosition.x, [this, e] { mouseDrag(e); });
}

// The frequency lines and labels a zoomed plot has room for, each easing in as they move apart; in the axis' own
// coordinates, like paintGrid.
void EQCurveComponent::paintFineGrid(juce::Graphics& g, float w, float h) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto plot = plotArea();
    const float axisX = axisArea().getX();
    const float s = dotScale();
    const auto zoomedIn = (float)juce::jlimit(0.0, 1.0, zoom_->view().zoom() - 1.0);
    const float pxPerOctave = w / std::log2(FrequencyGrid::kMaxFreq / FrequencyGrid::kMinFreq);
    const float tenK = FrequencyGrid::freqToX(10000.0f, w);
    g.setFont(juce::Font(juce::FontOptions(9.5f * s)));
    for (const auto& line :
         synth::ui::fineFrequencyLines(freqAtX(plot.getX()), freqAtX(plot.getRight()), (double)(pxPerOctave / s))) {
        const float x = FrequencyGrid::freqToX(line.hz, w);
        const float snapped = std::floor(axisX + x) - axisX;
        g.setColour(colors.border.withAlpha(0.25f * line.alpha * zoomedIn));
        g.fillRect(snapped, 0.0f, 1.0f, h);
        float label = line.labelAlpha * zoomedIn;
        if (x < tenK) // "10kHz" stands left of its line
            label *= juce::jlimit(0.0f, 1.0f, ((tenK - x) / s - 75.0f) / 20.0f);
        if (label <= 0.0f)
            continue;
        g.setColour(colors.textMuted.withMultipliedAlpha(label));
        g.drawText(line.label + "Hz", juce::Rectangle<float>(snapped + 3.0f, 2.0f, 48.0f * s, 12.0f * s),
                   juce::Justification::left, false);
    }
}
