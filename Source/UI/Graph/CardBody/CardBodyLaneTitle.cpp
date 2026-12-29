// CardBodyLaneTitle.cpp -- the title strip of a lane grid. A Sync button that switches one control reads as that
// control's (it ends the control's caption); one that switches several is the lane's, so it stands on the lane's title,
// at the right end, and the strip of every lane in the grid grows by the same amount so their titles and rules stay on
// one line.
#include "CardBodyLaneTitle.h"
#include "UI/Graph/CardWidgets/PitchKeyPill.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <set>

namespace synth::cardbody {

namespace {

using Theme = synth::theme::AppLookAndFeel;

constexpr int kSyncButtonPad = 6;  // beside the word that sizes the button, inside it
constexpr int kTitleSyncClear = 8; // between the title's words and the button
constexpr int kBoldRoomPerLetter = 2;
constexpr int kKeyTitleLift = 4; // the Song key switch is taller than the words: both rise so it clears the rule
constexpr int kKeyHeight = synth::ui::PitchKeyPill::kHeight;

static_assert(kLaneTitleButtonHeight == Theme::kTogglePillHeight, "the title's button is the shared pill");
static_assert(kLaneTitleButtonBand % 2 == 0, "the strip is an even number of pixels");

// Counted over the whole card, not the lane: moving one of the controls to another lane never moves the button.
bool switchesSeveralControls(const CardBodyPlan& plan, const juce::String& paramId) {
    std::set<int> groups;
    for (const auto& item : plan.items)
        if (item.swapGroup >= 0 && item.when.has_value() && item.when->param == paramId)
            groups.insert(item.swapGroup);
    return groups.size() > 1;
}

} // namespace

int laneTitleSyncOf(const CardBodyPlan& plan, int section) {
    if (section < 0 || section >= (int)plan.sections.size())
        return -1;
    const auto& lane = plan.sections[(size_t)section];
    if (!lane.lane || !lane.hasHeader())
        return -1;
    for (int index : lane.items) {
        const auto& item = plan.items[(size_t)index];
        if (item.param == nullptr || !item.isLaneSync(plan))
            continue;
        const auto& id = item.param->paramID;
        // A lane that is one look of two is swapped whole by its button (the ADSR's Separate Time and Tempo).
        if ((lane.visibleWhen.has_value() && lane.visibleWhen->param == id) || switchesSeveralControls(plan, id))
            return index;
    }
    return -1;
}

int laneSyncWidth(const CardBodyItem& button) {
    return Theme::uiTextWidth(button.captionText(), Theme::kTogglePillFontHeight) + 2 * kSyncButtonPad;
}

int laneTitleWidthWithSync(int titleWidth, int syncWidth) { return titleWidth + 2 * (kTitleSyncClear + syncWidth); }

// The switch leaves the words no slack, so the room their bold weight needs is added here: a set amount per letter, not
// the drawn width, which differs by a few pixels between platforms while a card must not.
int laneTitleWidthWithKey(int titleWidth, int letters) {
    return titleWidth + letters * kBoldRoomPerLetter + kTitleSyncClear + synth::ui::PitchKeyPill::kWidth;
}

// The Song key switch lifts every title of the grid instead of growing the strip, so the card keeps its height.
LaneChromeRects laneChromeRectsOf(const LaneGridPlace& place, int index, bool titled, int syncWidth, bool key) {
    const auto slot = place.slots[(size_t)index];
    const auto usable = place.usable[(size_t)index];
    const int y = slot.getY();
    const bool button = place.titleBand == kLaneTitleButtonBand;
    LaneChromeRects out;
    if (index > 0)
        out.divider = {slot.getX() - kLaneRuleWidth, y, kLaneRuleWidth, slot.getHeight()};
    // The words share the button's centre line, in every lane of the grid.
    const int titleY = button ? y + kLaneTitleButtonTop + (kLaneTitleButtonHeight - kLaneTitleHeight) / 2
                              : y - (place.titleKey ? kKeyTitleLift : 0);
    out.header = {usable.getX(), titleY, usable.getWidth(), kLaneTitleHeight};
    if (titled)
        out.titleRule = {usable.getX(), y + place.titleBand - kLaneTitleGap - kLaneRuleWidth, usable.getWidth(),
                         kLaneRuleWidth};
    if (syncWidth > 0) {
        out.titleSync = {usable.getRight() - syncWidth, y + kLaneTitleButtonTop, syncWidth, kLaneTitleButtonHeight};
        // The same room off both ends, so the words stay centred over the lane and never run under the button.
        out.header.reduce(kTitleSyncClear + syncWidth, 0);
    }
    if (key) {
        out.titleKey = out.header.removeFromRight(synth::ui::PitchKeyPill::kWidth)
                           .withSizeKeepingCentre(synth::ui::PitchKeyPill::kWidth, kKeyHeight);
        out.header.removeFromRight(kTitleSyncClear);
    }
    return out;
}

} // namespace synth::cardbody
