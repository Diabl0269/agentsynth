// FilterShapesAdapter.cpp -- the Filter's Custom shapes behind the generic shape list interface.
#include "FilterShapesAdapter.h"
#include "Modules/Filter/CustomFilterBlend.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "PitchGrid.h"
#include "UI/ModuleViews/CurveEditor/CurveGrid.h"
#include "UI/ModuleViews/FrequencyFineGrid.h"
#include <cmath>

namespace synth::ui {

namespace {
using synth::CustomFilterShape;
using synth::CustomFilterShapes;

ShapeItem toItem(const CustomFilterShape& shape) {
    return {shape.name, shape.curve, shape.position, shape.colour, shape.colourIndex};
}
} // namespace

FilterShapesAdapter::FilterShapesAdapter(FilterModule& module, AppUndoManager* undo, juce::AudioProcessorGraph& graph,
                                         juce::AudioProcessorGraph::NodeID nodeId, juce::String moduleName)
    : ModuleShapesAdapter(module, undo, graph, nodeId, std::move(moduleName))
    , filter_(module)
    , undo_(undo)
    , graph_(graph) {}

std::vector<ShapeItem> FilterShapesAdapter::getShapes() const {
    std::vector<ShapeItem> out;
    for (const auto& shape : filter_.getCustomShapes().shapes)
        out.push_back(toItem(shape));
    return out;
}

/** The module sanitises what it is given (names, positions, curves, the shape cap) and hands the audio thread a
    new table. */
void FilterShapesAdapter::setShapes(const std::vector<ShapeItem>& shapes) {
    CustomFilterShapes list;
    for (const auto& item : shapes)
        list.shapes.push_back({item.name, item.curve, item.position, item.colour, item.colourIndex});
    filter_.setCustomShapes(list);
}

int FilterShapesAdapter::getGeneration() const { return filter_.getCustomShapesGeneration(); }

int FilterShapesAdapter::getMaxShapes() const { return CustomFilterShapes::kMaxShapes; }

/** A copy of the blend the cursor is on, kept to the points it needs (at most 16), so the new shape sounds as the
 * filter does now. */
ShapeItem FilterShapesAdapter::makeShapeAt(float x, float y) const {
    const auto blend = customfilter::blendedGridDb(filter_.getCustomShapes(), filter_.getModulatedMorphX(),
                                                   filter_.getModulatedMorphY(), filter_.getDisplayMorphZ(),
                                                   filter_.getModulatedExtra());
    ShapeItem item;
    item.curve = customfilter::curveFromGridDb(blend, 16);
    item.position = {x, y};
    if (const auto z = filter_.getDisplayMorphZ())
        item.position.push_back(*z); // it sits where its sound was heard
    return item;
}

LfoCustomWave FilterShapesAdapter::blendCurveAt(const ShapeCursor& cursor) const {
    const auto blend =
        customfilter::blendedGridDb(filter_.getCustomShapes(), cursor.at.x, cursor.at.y, cursor.depth, cursor.extra);
    LfoCustomWave wave;
    wave.points.reserve(blend.size());
    for (size_t i = 0; i < blend.size(); ++i)
        wave.points.push_back({(float)i / (float)(blend.size() - 1),
                               juce::jlimit(0.0f, 1.0f, CustomFilterShapes::dbToY(blend[i])), 0.0f});
    return wave;
}

/** Frequency across (100, 1k and 10k labelled on the log axis) and dB up, with 0 dB as the bright line. */
std::optional<curvegrid::AxisGuides> FilterShapesAdapter::getAxisGuides() const {
    curvegrid::AxisGuides guides;
    guides.x = {{CustomFilterShapes::hzToX(100.0f), "100"},
                {CustomFilterShapes::hzToX(1000.0f), "1k"},
                {CustomFilterShapes::hzToX(10000.0f), "10k"}};
    guides.y = {{CustomFilterShapes::dbToY(6.0f), "+6"},
                {CustomFilterShapes::dbToY(0.0f), "0 dB", true},
                {CustomFilterShapes::dbToY(-12.0f), "-12"},
                {CustomFilterShapes::dbToY(-24.0f), "-24"},
                {CustomFilterShapes::dbToY(-36.0f), "-36"}};
    guides.fineX = [](double from, double to, double pxPerUnit) {
        const float octave = CustomFilterShapes::hzToX(2000.0f) - CustomFilterShapes::hzToX(1000.0f);
        std::vector<curvegrid::FineGuide> lines;
        for (const auto& line : fineFrequencyLines(CustomFilterShapes::xToHz((float)from),
                                                   CustomFilterShapes::xToHz((float)to), pxPerUnit * octave))
            lines.push_back({CustomFilterShapes::hzToX(line.hz), line.label, line.alpha, line.labelAlpha});
        return lines;
    };
    return guides;
}

/** The Filter's grid is the frequency rows: Octaves, Notes or Harmonics across and its own Level step
    (PitchGrid.h builds the lines). */
std::optional<ShapeGridOffer> FilterShapesAdapter::getGridOffer() const {
    ShapeGridOffer offer;
    offer.control = ShapeGridOffer::Control::pitchRows;
    offer.names = pitchgrid::kindNames();
    offer.title = "Grid";
    offer.tooltip = "Grid: what the curve snaps to across frequency (Off: free)";
    return offer;
}

float FilterShapesAdapter::getPlayedNoteHz() const { return filter_.getLastPlayedPitchHz(); }

/** The same reading the card's response view shows: the module's spectrum buffer. */
const std::vector<float>* FilterShapesAdapter::updateSpectrum() {
    spectrum_.analyse(filter_.getSpectrumBuffer(), filter_.getLastSampleRate(),
                      filter_.isMuted() && !filter_.isAuditionAudible());
    return &spectrum_.getDb();
}

/** The card's Show response curve: the shapes blended at the morph cursor, shifted, scaled and given the resonant
    bell, from the module's live (modulated) values. */
std::vector<float> FilterShapesAdapter::responseDb() const {
    return synth::customfilter::responseGridDb(filter_.getCustomShapes(), filter_.getModulatedMorphX(),
                                               filter_.getModulatedMorphY(), filter_.getModulatedShift(),
                                               filter_.getModulatedDepth(), filter_.getCurrentCutoff(),
                                               filter_.getModulatedResonance(), filter_.getResonanceMode(),
                                               filter_.getDisplayMorphZ(), filter_.getModulatedExtra());
}

std::vector<ShapeStartFrom> FilterShapesAdapter::getStartFrom() const {
    std::vector<ShapeStartFrom> out;
    for (int i = 0; i < CustomFilterShapes::kNumPresets; ++i) {
        const auto preset = static_cast<CustomFilterShapes::Preset>(i);
        out.push_back({CustomFilterShapes::presetName(preset), CustomFilterShapes::presetCurve(preset)});
    }
    return out;
}

std::vector<ShapeStartFrom> FilterShapesAdapter::getCornerFills() const {
    std::vector<ShapeStartFrom> out;
    for (const auto& shape : synth::shapes::ShapeLibrary::factoryShapes(synth::shapes::ShapeKind::Filter))
        out.push_back({shape.name, shape.curve});
    return out;
}

/** Periodic draw shapes swing between -18 dB and +6 dB, three cycles across the audible range (a pitch grid puts a
    peak on each line instead). */
ShapeDrawRange FilterShapesAdapter::getDrawRange() const {
    return {CustomFilterShapes::dbToY(-18.0f), CustomFilterShapes::dbToY(6.0f), 3};
}

MorphPerNote FilterShapesAdapter::getPerNote() const { return filter_.getCustomPerNote(); }

/** The settings are part of the module's extra state, so beginEdit/endEdit record them like a shape edit. */
void FilterShapesAdapter::setPerNote(const MorphPerNote& perNote) { filter_.setCustomPerNote(perNote); }

/** Mono and Poly alike: a mono Filter's notes come from its one Pitch input (ch19). */
PitchInput FilterShapesAdapter::pitchInput() const { return hooks_.state ? hooks_.state() : PitchInput::Connected; }

MorphNoteDots::Dots FilterShapesAdapter::noteDots() const {
    const auto* dots = filter_.getCustomNoteDots();
    return dots != nullptr ? onlyHeld(dots->read(), held_) : MorphNoteDots::Dots{};
}

void FilterShapesAdapter::pollHeldNotes() {
    const bool plays = hooks_.held && getPerNote().mode != MorphPerNote::Mode::Off;
    held_ = plays ? hooks_.held() : std::nullopt;
}

/** The mode write and the cable are one structural undo step, so one undo takes both back. */
bool FilterShapesAdapter::setPerNoteConnectingPitch(const MorphPerNote& perNote) {
    if (!needsPitch(perNote.mode) || undo_ == nullptr || !hooks_.connect || pitchInput() != PitchInput::Missing)
        return ShapeListAdapter::setPerNoteConnectingPitch(perNote);
    undo_->recordStructuralChange(graph_, [this, &perNote] {
        filter_.setCustomPerNote(perNote);
        hooks_.connect();
    });
    return true;
}

juce::String FilterShapesAdapter::getWindowTitle() const { return "Filter shapes: " + moduleName_; }

float FilterShapesAdapter::getReferenceLevel() const { return CustomFilterShapes::dbToY(0.0f); }

} // namespace synth::ui
