#include "TableSketch.h"
#include "WavetableFormulaTable.h"
#include <algorithm>

namespace wavetable {

using synth::LfoCustomWave;
using synth::shapes::DrawnFormula;
using synth::shapes::ShapeFormula;

namespace {

double positionOf(int frame, int count) { return count > 1 ? (double)frame / (count - 1) : 0.0; }

DrawnTable framesOf(const ShapeFormula& formula) {
    if (!formula.usesW()) {
        DrawnTable one;
        one.frames.push_back(DrawnFrame::fromFormula(formula.getText()));
        return one;
    }
    const auto built = buildFormulaTable(formula);
    return DrawnTable::fromTable(*built, -1);
}

// `other` with the stretch that differs between `before` and `after` taken from `after`.
Cycle grafted(Cycle other, const Cycle& before, const Cycle& after) {
    for (size_t i = 0; i < other.size(); ++i)
        if (std::abs(after[i] - before[i]) > 1.0e-4f)
            other[i] = after[i];
    return other;
}

} // namespace

TableSketch::TableSketch(DrawnFormula shape)
    : shape_(std::move(shape)) {}

TableSketch::TableSketch(DrawnTable table, int frame, const juce::String& formula)
    : table_(std::move(table)) {
    frame_ = juce::jlimit(0, juce::jmax(0, (int)table_->frames.size() - 1), frame);
    shape_ = DrawnFormula(ShapeFormula::Variables::xAndW, positionOf(frame_, (int)table_->frames.size()));
    if (formula.isNotEmpty()) {
        shape_.type(formula);
        whole_ = shape_.isUsable();
    }
    if (!whole_)
        showFrame();
}

std::optional<ShapeFormula> TableSketch::wholeFormula() const { return whole_ ? shape_.getFormula() : std::nullopt; }

const DrawnTable& TableSketch::table() const {
    static const DrawnTable none;
    if (!table_.has_value())
        return none;
    if (!whole_ || !shape_.getFormula().has_value())
        return *table_;
    if (!baked_.has_value())
        baked_ = framesOf(*shape_.getFormula());
    return *baked_;
}

// The frames a whole formula makes become the table's own, ready for one of them to change.
void TableSketch::ownFrames() {
    if (!whole_)
        return;
    table_ = table();
    baked_.reset();
    whole_ = false;
    frame_ = juce::jlimit(0, (int)table_->frames.size() - 1, frame_);
}

void TableSketch::showFrame() {
    const auto& frame = *table_->frames[(size_t)frame_];
    if (frame.kind == DrawnFrame::Kind::formula)
        shape_.type(frame.text);
    else
        shape_.draw(frame.wave());
}

void TableSketch::replaceFrame(FramePtr frame) {
    if (changesAll_)
        std::fill(table_->frames.begin(), table_->frames.end(), frame);
    else
        table_->frames[(size_t)frame_] = std::move(frame);
}

void TableSketch::type(const juce::String& text) {
    baked_.reset();
    shape_.type(text);
    if (!table_.has_value() || !shape_.getFormula().has_value())
        return;
    const bool wasWhole = whole_;
    whole_ = shape_.getFormula()->usesW() || !framesShown_ || (wasWhole && numFrames() == 1);
    if (whole_) {
        frame_ = juce::jlimit(0, numFrames() - 1, frame_);
        return;
    }
    replaceFrame(DrawnFrame::fromFormula(text));
}

void TableSketch::draw(LfoCustomWave wave) {
    if (!table_.has_value()) {
        shape_.draw(std::move(wave));
        return;
    }
    ownFrames();
    const auto before = table_->frames[(size_t)frame_]->cycle();
    const auto drawn = DrawnFrame::fromWave(std::move(wave));
    if (changesAll_) {
        const auto after = drawn->cycle();
        for (auto& frame : table_->frames)
            frame = DrawnFrame::fromCycle(grafted(frame->cycle(), before, after));
    }
    table_->frames[(size_t)frame_] = drawn;
    shape_.draw(drawn->drawing);
}

void TableSketch::showFrames() { framesShown_ = true; }

void TableSketch::select(int frame) {
    if (!table_.has_value())
        return;
    frame_ = juce::jlimit(0, numFrames() - 1, frame);
    if (whole_)
        shape_.setPictureW(positionOf(frame_, numFrames()));
    else
        showFrame();
}

bool TableSketch::duplicateFrame() { return table_.has_value() && addFrames({shownFrame()}); }

bool TableSketch::addFrames(const std::vector<FramePtr>& added) {
    const int room = DrawnTable::kMaxFrames - numFrames();
    if (!table_.has_value() || added.empty() || room <= 0)
        return false;
    ownFrames();
    const auto last = added.begin() + juce::jmin(room, (int)added.size());
    table_->frames.insert(table_->frames.begin() + frame_ + 1, added.begin(), last);
    ++frame_;
    showFrame();
    return true;
}

bool TableSketch::moveFrame(int delta) { return moveFrameTo(frame_, frame_ + delta); }

bool TableSketch::moveFrameTo(int from, int to) {
    if (from == to || !juce::isPositiveAndBelow(from, numFrames()) || !juce::isPositiveAndBelow(to, numFrames()))
        return false;
    ownFrames();
    auto& frames = table_->frames;
    const auto moved = frames[(size_t)from];
    frames.erase(frames.begin() + from);
    frames.insert(frames.begin() + to, moved);
    frame_ = to;
    showFrame();
    return true;
}

bool TableSketch::removeFrame() {
    if (numFrames() < 2)
        return false;
    ownFrames();
    table_->frames.erase(table_->frames.begin() + frame_);
    frame_ = juce::jmin(frame_, (int)table_->frames.size() - 1);
    showFrame();
    return true;
}

void TableSketch::setTable(DrawnTable table) {
    if (!table_.has_value() || table.frames.empty())
        return;
    table_ = std::move(table);
    baked_.reset();
    whole_ = false;
    frame_ = 0;
    showFrame();
}

void TableSketch::setBetween(DrawnTable::Between between) {
    if (table().between == between || !table_.has_value())
        return;
    const bool one = numFrames() < 2;
    if (!one)
        ownFrames(); // a formula's own table only fades
    if (!whole_)
        table_->between = between;
    if (!whole_)
        showFrame();
}

void TableSketch::changeEach(const std::function<FramePtr(const FramePtr&)>& change) {
    ownFrames();
    if (changesAll_)
        for (auto& frame : table_->frames)
            frame = change(frame);
    else
        table_->frames[(size_t)frame_] = change(table_->frames[(size_t)frame_]);
    showFrame();
}

void TableSketch::tidy(Tidy tidy) {
    if (table_.has_value())
        changeEach([tidy](const FramePtr& frame) { return tidied(frame, tidy); });
}

void TableSketch::setHarmonics(const HarmonicChanges& changes) {
    if (table_.has_value())
        changeEach(
            [&](const FramePtr& frame) { return DrawnFrame::fromCycle(withHarmonics(frame->cycle(), changes)); });
}

std::vector<Harmonic> TableSketch::harmonics() const { return harmonicsOf(shownFrame()->cycle()); }

const FramePtr& TableSketch::shownFrame() const {
    return table().frames[(size_t)juce::jlimit(0, numFrames() - 1, frame_)];
}

bool TableSketch::operator==(const TableSketch& other) const {
    return shape_ == other.shape_ && frame_ == other.frame_ && whole_ == other.whole_ &&
           framesShown_ == other.framesShown_ && table_ == other.table_;
}

} // namespace wavetable
