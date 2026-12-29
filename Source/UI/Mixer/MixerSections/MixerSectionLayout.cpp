// Concern: MixerSectionLayout's shared section state -- snapping, fitting the sections into a
// column, the divider gestures and persistence, and where the value fields sit in a strip.
#include "MixerSectionLayout.h"

#include "UI/Mixer/MixerFader.h"
#include "UI/Mixer/MixerLoudnessReadouts.h"
#include "UI/Mixer/MixerValueField.h"

#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
size_t indexOf(MixerSection section) noexcept { return (size_t)section; }

// Everything a column lays out that is not a section, the pan knob or the fader itself.
constexpr int fixedChrome() noexcept {
    return 2 * MixerSectionLayout::kColumnInset + MixerSectionLayout::kHeaderHeight +
           MixerSectionLayout::kSectionCount * MixerSectionLayout::kDividerHeight +
           MixerSectionLayout::kMeterReadoutHeight + MixerSectionLayout::kMsRowHeight;
}
} // namespace

int MixerSectionLayout::rowHeightOf(MixerSection section) noexcept {
    switch (section) {
    case MixerSection::Inserts:
        return kInsertRowHeight;
    case MixerSection::Sends:
        return kSendRowHeight;
    case MixerSection::Eq:
        return kEqHeight;
    }
    return kInsertRowHeight;
}

int MixerSectionLayout::defaultHeightOf(MixerSection section) noexcept {
    switch (section) {
    case MixerSection::Inserts:
        return kDefaultInsertRows * kInsertRowHeight;
    case MixerSection::Sends:
        return kDefaultSendRows * kSendRowHeight;
    case MixerSection::Eq:
        return kEqHeight;
    }
    return kEqHeight;
}

const char* MixerSectionLayout::nameOf(MixerSection section) noexcept {
    switch (section) {
    case MixerSection::Inserts:
        return "Inserts";
    case MixerSection::Sends:
        return "Sends";
    case MixerSection::Eq:
        return "EQ";
    }
    return "";
}

// The EQ section is one fixed-height curve, so it never takes a user height: a drag on its divider
// snaps straight back to kEqHeight.
int MixerSectionLayout::snapHeight(MixerSection section, int px) noexcept {
    if (section == MixerSection::Eq)
        return kEqHeight;
    const int row = rowHeightOf(section);
    const int rows = (int)std::lround((double)px / (double)row);
    return std::clamp(rows, 1, kMaxRows) * row;
}

int MixerSectionLayout::getRequestedHeight(MixerSection section) const noexcept { return requested_[indexOf(section)]; }

void MixerSectionLayout::setRequestedHeight(MixerSection section, int px) {
    const int snapped = snapHeight(section, px);
    if (requested_[indexOf(section)] == snapped)
        return;
    requested_[indexOf(section)] = snapped;
    notifyGeometry();
}

int MixerSectionLayout::getRowCount(MixerSection section) const noexcept {
    return getRequestedHeight(section) / rowHeightOf(section);
}

void MixerSectionLayout::resetToDefault(MixerSection section) {
    setRequestedHeight(section, defaultHeightOf(section));
    notifyCommitted();
}

bool MixerSectionLayout::isHidden(MixerSection section) const noexcept { return hidden_[indexOf(section)]; }

void MixerSectionLayout::setHidden(MixerSection section, bool hidden) {
    if (hidden_[indexOf(section)] == hidden)
        return;
    hidden_[indexOf(section)] = hidden;
    shownAmount_[indexOf(section)] = hidden ? 0.0f : 1.0f; // an owner that tweens it overrides this in the notify
    notifyGeometry();
    notifyCommitted();
}

float MixerSectionLayout::getShownAmount(MixerSection section) const noexcept { return shownAmount_[indexOf(section)]; }

void MixerSectionLayout::setShownAmount(MixerSection section, float amount) noexcept {
    shownAmount_[indexOf(section)] = std::clamp(amount, 0.0f, 1.0f);
}

// Fits the sections into a column `columnHeight` px tall. With room to spare every section gets its
// requested height (a hidden one its 14 px strip) and the fader takes the rest. When the column is
// too short to also leave the fader kMinFaderHeight, the shortfall is taken lowest priority first --
// EQ, then Sends, then Inserts, then the pan knob -- so the fader is the last thing to give way.
// The result depends only on this layout and `columnHeight`, which is what keeps every column's
// sections, and so every fader, on the same lines.
MixerSectionLayout::Geometry MixerSectionLayout::resolve(int columnHeight) const noexcept {
    std::array<int, kSectionCount> heights{};
    for (size_t i = 0; i < heights.size(); ++i)
        heights[i] =
            kCollapsedHeight + (int)std::lround((double)(requested_[i] - kCollapsedHeight) * (double)shownAmount_[i]);
    int pan = kPanHeight;

    int deficit = fixedChrome() + kMinFaderHeight + pan - columnHeight;
    for (const auto& h : heights)
        deficit += h;
    auto reclaim = [&deficit](int& budget) {
        if (deficit <= 0)
            return;
        const int taken = std::min(budget, deficit);
        budget -= taken;
        deficit -= taken;
    };
    reclaim(heights[indexOf(MixerSection::Eq)]);
    reclaim(heights[indexOf(MixerSection::Sends)]);
    reclaim(heights[indexOf(MixerSection::Inserts)]);
    reclaim(pan);

    Geometry g;
    int y = kColumnInset + kHeaderHeight;
    for (size_t i = 0; i < heights.size(); ++i) {
        g.sectionTop[i] = y;
        g.sectionHeight[i] = heights[i];
        y += heights[i];
        g.dividerTop[i] = y;
        y += kDividerHeight;
    }
    g.panTop = y;
    g.panHeight = pan;
    y += pan;
    g.readoutTop = y;
    y += kMeterReadoutHeight;
    g.faderTop = y;
    g.msTop = std::max(y, columnHeight - kColumnInset - kMsRowHeight);
    g.faderHeight = std::max(0, g.msTop - y);
    return g;
}

int MixerSectionLayout::requiredColumnHeight() const noexcept {
    int total = fixedChrome() + kPanHeight + kMinFaderHeight;
    for (size_t i = 0; i < requested_.size(); ++i)
        total += hidden_[i] ? kCollapsedHeight : requested_[i];
    return total;
}

void MixerSectionLayout::setHoveredDivider(int dividerIndex) {
    if (hoveredDivider_ == dividerIndex)
        return;
    hoveredDivider_ = dividerIndex;
    notifyAppearance();
}

void MixerSectionLayout::beginDividerDrag(MixerSection section) {
    draggingDivider_ = (int)section;
    dragStartHeight_ = getRequestedHeight(section);
    notifyAppearance();
}

// Absolute from the drag start, never an accumulated delta: when the drag grows the bottom dock the
// whole panel moves up under the pointer, so only the pointer's own travel is a stable reference.
// Dragging a hidden section's divider shows it again at the dragged height.
void MixerSectionLayout::dragDividerBy(MixerSection section, int deltaPx) {
    if (draggingDivider_ != (int)section)
        return;
    if (isHidden(section)) {
        if (deltaPx <= 0)
            return;
        hidden_[indexOf(section)] = false;
        shownAmount_[indexOf(section)] = 1.0f;
        dragStartHeight_ = kCollapsedHeight; // the strip is where the section grows from
        requested_[indexOf(section)] = snapHeight(section, dragStartHeight_ + deltaPx);
        notifyGeometry();
        return;
    }
    setRequestedHeight(section, dragStartHeight_ + deltaPx);
}

void MixerSectionLayout::endDividerDrag() {
    if (draggingDivider_ < 0)
        return;
    draggingDivider_ = -1;
    notifyAppearance();
    notifyCommitted();
}

void MixerSectionLayout::loadFrom(const juce::PropertySet& settings) {
    requested_[indexOf(MixerSection::Inserts)] = snapHeight(
        MixerSection::Inserts, settings.getIntValue(kInsertsHeightKey, defaultHeightOf(MixerSection::Inserts)));
    requested_[indexOf(MixerSection::Sends)] =
        snapHeight(MixerSection::Sends, settings.getIntValue(kSendsHeightKey, defaultHeightOf(MixerSection::Sends)));
    hidden_[indexOf(MixerSection::Inserts)] = settings.getBoolValue(kInsertsHiddenKey, false);
    hidden_[indexOf(MixerSection::Sends)] = settings.getBoolValue(kSendsHiddenKey, false);
    hidden_[indexOf(MixerSection::Eq)] = settings.getBoolValue(kEqHiddenKey, false);
    for (size_t i = 0; i < shownAmount_.size(); ++i)
        shownAmount_[i] = hidden_[i] ? 0.0f : 1.0f;
    notifyGeometry();
}

void MixerSectionLayout::saveTo(juce::PropertySet& settings) const {
    settings.setValue(kInsertsHeightKey, getRequestedHeight(MixerSection::Inserts));
    settings.setValue(kSendsHeightKey, getRequestedHeight(MixerSection::Sends));
    settings.setValue(kInsertsHiddenKey, isHidden(MixerSection::Inserts));
    settings.setValue(kSendsHiddenKey, isHidden(MixerSection::Sends));
    settings.setValue(kEqHiddenKey, isHidden(MixerSection::Eq));
}

void MixerSectionLayout::notifyGeometry() {
    if (onGeometryChanged)
        onGeometryChanged();
}

void MixerSectionLayout::notifyAppearance() {
    if (onAppearanceChanged)
        onAppearanceChanged();
}

void MixerSectionLayout::notifyCommitted() {
    if (onCommitted)
        onCommitted();
}

// Master's loudness readouts (declared in MixerLoudnessReadouts.h). The row keeps kMeterRingClearance at both ends,
// so neither field touches the column's focus ring.
MixerLoudnessBounds mixerLoudnessBounds(juce::Rectangle<int> row) {
    using Layout = MixerSectionLayout;
    const int withLabels = Layout::kLoudnessLabelHeight + Layout::kReadoutFieldHeight;
    const bool labelled = row.getHeight() >= withLabels;
    const int room = row.getHeight() - 2 * Layout::kPanRowGap;
    auto area = row.reduced(Layout::kMeterRingClearance, 0);
    const int cellWidth = (area.getWidth() - Layout::kLoudnessGap) / MixerLoudnessReadouts::kNumCells;
    if (cellWidth <= 0 || (!labelled && room < Layout::kPanGroupMinHeight))
        return {};
    const int fieldHeight = labelled ? Layout::kReadoutFieldHeight : juce::jmin(room, Layout::kReadoutFieldHeight);
    area = area.withSizeKeepingCentre(area.getWidth(), labelled ? withLabels : fieldHeight);
    MixerLoudnessBounds out;
    for (size_t cell = 0; cell < out.field.size(); ++cell) {
        auto column = area.removeFromLeft(cellWidth);
        area.removeFromLeft(Layout::kLoudnessGap);
        out.field[cell] = column.removeFromBottom(fieldHeight);
        out.label[cell] = column;
    }
    return out;
}

// Where the value fields sit in a strip (declared in MixerValueField.h; here because the numbers are the section
// layout's).
// The knob is the row's height less a gap above and below (24 px in the 28 px row) and the group, knob plus gap plus
// field, is centred in the row both ways. Below kPanGroupMinHeight there is no room for a legible number, so the
// whole group steps aside instead of squeezing or overlapping.
MixerPanGroupBounds mixerPanGroupBounds(juce::Rectangle<int> row) {
    const int room = row.getHeight() - 2 * MixerSectionLayout::kPanRowGap;
    if (room < MixerSectionLayout::kPanGroupMinHeight)
        return {};
    const int knobSize = juce::jmin(room, MixerSectionLayout::kPanKnobSize);
    const int fieldHeight = juce::jmin(room, MixerSectionLayout::kPanFieldHeight);
    const int fieldWidth =
        juce::jmin(MixerSectionLayout::kPanFieldWidth, row.getWidth() - knobSize - MixerSectionLayout::kPanGroupGap);
    if (fieldWidth <= 0)
        return {};
    const int groupWidth = knobSize + MixerSectionLayout::kPanGroupGap + fieldWidth;
    const int left = row.getX() + (row.getWidth() - groupWidth) / 2;
    MixerPanGroupBounds out;
    out.knob = juce::Rectangle<int>(left, row.getY() + (row.getHeight() - knobSize) / 2, knobSize, knobSize);
    out.field = juce::Rectangle<int>(out.knob.getRight() + MixerSectionLayout::kPanGroupGap,
                                     row.getY() + (row.getHeight() - fieldHeight) / 2, fieldWidth, fieldHeight);
    return out;
}

juce::Rectangle<int> mixerReadoutFieldBounds(juce::Rectangle<int> slot, int width) {
    const int w = juce::jmin(width, slot.getWidth());
    return juce::Rectangle<int>(slot.getX() + (slot.getWidth() - w) / 2,
                                slot.getY() + MixerSectionLayout::kValueFieldTopGap, w,
                                MixerSectionLayout::kReadoutFieldHeight);
}

juce::Rectangle<int> MixerFader::sliderBoundsFor(juce::Rectangle<int> fader) {
    return fader.withTrimmedTop(MixerSectionLayout::kMeterReadoutHeight);
}

juce::Rectangle<int> mixerLevelFieldBounds(juce::Rectangle<int> fader) {
    return mixerReadoutFieldBounds(fader.withHeight(MixerSectionLayout::kMeterReadoutHeight),
                                   MixerSectionLayout::kLevelFieldWidth);
}

} // namespace synth::ui
