#pragma once

#include <array>
#include <functional>
#include <juce_data_structures/juce_data_structures.h>

// MixerSectionLayout.h (docs/mixer/panel.md#shared-sections): the Inserts/Sends/EQ section heights
// and hidden flags every mixer column shares. The panel owns one; columns read it and
// resolve the same geometry from the same column height, so every fader starts on the same line.
namespace synth::ui {

enum class MixerSection { Inserts = 0, Sends = 1, Eq = 2 };

class MixerSectionLayout {
public:
    static constexpr int kSectionCount = 3;
    static constexpr int kDividerHeight = 6;
    static constexpr int kCollapsedHeight = 14;
    static constexpr int kInsertRowHeight = 18;
    static constexpr int kSendRowHeight = 20;
    static constexpr int kEqHeight = 28;
    static constexpr int kDefaultInsertRows = 5; // 4 inserts plus the "+ Insert" row: 90 px
    static constexpr int kDefaultSendRows = 3;   // 2 sends plus "+ Send": 60 px
    static constexpr int kMaxRows = 16;

    // Column chrome every column kind lays out around the sections (pixels).
    static constexpr int kColumnInset = 2;
    static constexpr int kHeaderHeight = 24;
    static constexpr int kPanHeight = 28;
    // The readout line above the fader and meter: a level field over the fader and a peak field over the meter, each
    // kReadoutFieldHeight tall with kValueFieldTopGap above it inside the line.
    static constexpr int kMeterReadoutHeight = 18;
    static constexpr int kReadoutFieldHeight = 15;
    static constexpr int kValueFieldTopGap = 1;
    static constexpr int kLevelFieldWidth = 44;
    static constexpr int kMeterWidth = 32;
    static constexpr int kMeterToFaderGap = 2;
    // Kept free right of the meter and its peak field (on top of kColumnInset), so neither touches the column's
    // focus ring in any theme (Daylight's is the widest).
    static constexpr int kMeterRingClearance = 3;
    // The pan group: the knob and its value field, one block centred in the pan row. The knob is the row less a
    // kPanRowGap above and below (so 24 px in the 28 px row); below kPanGroupMinHeight of room the group steps aside.
    static constexpr int kPanKnobSize = 24;
    static constexpr int kPanFieldWidth = 40;
    static constexpr int kPanFieldHeight = 16;
    static constexpr int kPanGroupGap = 6;
    static constexpr int kPanRowGap = 2;
    static constexpr int kPanGroupMinHeight = 12;
    // Master's loudness readouts, in the row a strip shows its pan in: two fields of kReadoutFieldHeight side by side,
    // a label above each. A row too short for both drops the labels, then (under kPanGroupMinHeight of room, as the
    // pan group does) the readouts.
    static constexpr int kLoudnessLabelHeight = 12;
    static constexpr int kLoudnessGap = 4;
    static constexpr int kMsRowHeight = 20;
    static constexpr int kMinFaderHeight = 56;
    // The space kept between neighbouring parts of a column (pixels): the least that is not touching, and the inset
    // of the mute and solo buttons inside their row.
    static constexpr int kPartGap = 1;
    static constexpr int kMsButtonInset = 2;

    // Settings keys (the app-wide user settings file, like the bottom dock's height).
    static constexpr const char* kInsertsHeightKey = "mixerSectionInsertsHeight";
    static constexpr const char* kSendsHeightKey = "mixerSectionSendsHeight";
    static constexpr const char* kInsertsHiddenKey = "mixerSectionInsertsHidden";
    static constexpr const char* kSendsHiddenKey = "mixerSectionSendsHidden";
    static constexpr const char* kEqHiddenKey = "mixerSectionEqHidden";

    /** Column-local y positions and heights, all in pixels. */
    struct Geometry {
        std::array<int, kSectionCount> sectionTop{};
        std::array<int, kSectionCount> sectionHeight{};
        std::array<int, kSectionCount> dividerTop{};
        int panTop = 0;
        int panHeight = 0;
        int readoutTop = 0;
        int faderTop = 0;
        int faderHeight = 0;
        int msTop = 0;
    };

    static int rowHeightOf(MixerSection section) noexcept;
    static int defaultHeightOf(MixerSection section) noexcept;
    /** `px` rounded to whole rows of `section`, clamped to [1, kMaxRows] rows. */
    static int snapHeight(MixerSection section, int px) noexcept;
    static const char* nameOf(MixerSection section) noexcept;

    /** The user's height for `section` (EQ is fixed), before any fitting to a short column. */
    int getRequestedHeight(MixerSection section) const noexcept;
    void setRequestedHeight(MixerSection section, int px);
    int getRowCount(MixerSection section) const noexcept;
    void resetToDefault(MixerSection section);

    bool isHidden(MixerSection section) const noexcept;
    void setHidden(MixerSection section, bool hidden);
    void toggleHidden(MixerSection section) { setHidden(section, !isHidden(section)); }

    /** How open `section` is drawn right now, 1 = its requested height, 0 = the 14 px strip. It follows
     *  isHidden() at once unless the owner tweens it (the panel's fades call setShownAmount() each frame), so
     *  every column, Master included, slides its rows through the same heights. A hidden flip, a divider drag
     *  and a load all put it back on the logical state. */
    float getShownAmount(MixerSection section) const noexcept;
    /** Does not notify: the caller lays out again itself. */
    void setShownAmount(MixerSection section, float amount) noexcept;

    /** Every column's geometry for a column `columnHeight` px tall. */
    Geometry resolve(int columnHeight) const noexcept;
    /** The column height at which every section gets its full height and the fader its minimum. */
    int requiredColumnHeight() const noexcept;

    // ---- Divider gestures (hover, drag, reset), shared by the columns ----
    int getHoveredDivider() const noexcept { return hoveredDivider_; }
    void setHoveredDivider(int dividerIndex);
    int getDraggingDivider() const noexcept { return draggingDivider_; }
    void beginDividerDrag(MixerSection section);
    /** `deltaPx`: pointer travel since beginDividerDrag(), in screen pixels (down is positive). */
    void dragDividerBy(MixerSection section, int deltaPx);
    void endDividerDrag();

    void loadFrom(const juce::PropertySet& settings);
    void saveTo(juce::PropertySet& settings) const;

    /** Heights or hidden flags changed: every column re-lays out. */
    std::function<void()> onGeometryChanged;
    /** Hover or drag state changed: dividers repaint. */
    std::function<void()> onAppearanceChanged;
    /** A gesture finished (drag end, show/hide, reset): the owner persists. */
    std::function<void()> onCommitted;

private:
    void notifyGeometry();
    void notifyAppearance();
    void notifyCommitted();

    std::array<int, kSectionCount> requested_{kDefaultInsertRows * kInsertRowHeight, kDefaultSendRows* kSendRowHeight,
                                              kEqHeight};
    std::array<bool, kSectionCount> hidden_{false, false, false};
    std::array<float, kSectionCount> shownAmount_{1.0f, 1.0f, 1.0f};
    int hoveredDivider_ = -1;
    int draggingDivider_ = -1;
    int dragStartHeight_ = 0;
};

} // namespace synth::ui
