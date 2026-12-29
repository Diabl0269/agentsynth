// EvenSpacingTests.cpp -- drawn gaps are even numbers of pixels (4, 6, 8, 12, 16, 24). Every layout constant under
// Source/UI whose name says it is a space (gap, padding, inset, margin, clearance...) and whose value is odd must be
// even or be listed here with the reason: not a gap between two drawn things, a 1-2 px seam, or no room to grow.
#include "../SourceScan.h"
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <set>
#include <string>

namespace {

// "path under Source/UI:constant" -> why an odd value is right there. A stale entry fails too.
const std::map<std::string, std::string> kOddAllowed = {
    {"Assistant/AIChatComponent/ThinkingDots.h:kPad", "room for the dots' halo"},
    {"Chrome/ToolbarButton/ToolbarButton.h:kChipRingPad", "sum of the chip's focus ring clearances"},
    {"DrumMachine/DrumHitBlocks.h:kGapPx", "seam between hit blocks"},
    {"DrumMachine/DrumHitBlocks.h:kMinGappedPx", "block width below which the seam is dropped"},
    {"DrumMachine/DrumMachineMarks.cpp:kPlayTickInset", "tick mark drawn inside a cell"},
    {"DrumMachine/DrumRowLabels.cpp:kNameRowGap", "1 px seam between row labels"},
    {"Graph/CardBody/CardBodyLanes.h:kLaneTitleButtonClear", "the pill stands 1 px inside its box, so 8 px show"},
    {"Graph/CardLayoutEditor/OnCard/CardLayoutOutline.h:kInset", "outline stroke kept inside its bounds"},
    {"Graph/CardWidgets/CardChipPaint.h:kCardChipFillGap", "ring band round a chip's fill"},
    {"Graph/CardWidgets/CardChipPaint.h:kCardChipGlyphInset", "glyph inset inside a chip"},
    {"Graph/CardWidgets/CardFader.cpp:kModBarGap", "modulation bar drawn beside the track"},
    {"Graph/CardWidgets/CardFader.cpp:kModBarHitPad", "hit slop"},
    {"Graph/CardWidgets/CardXYPad.cpp:kCursorRingClear", "ring round the cursor"},
    {"Graph/ModuleComponent/ModuleComponent.h:kMacroPortWidgetJackInset", "a jack's centre position"},
    {"Graph/ModuleComponent/SamplerChrome/SamplerKeyStrip.cpp:kBandGap", "1 px seam"},
    {"Layout/FocusRing.h:kFocusRingGap", "focus ring clearance"},
    {"Macros/MacroPortConfigDialog/MacroPortConfigDialog.h:kSectionHeaderGap",
     "a label box is taller than its letters, so 6 px show (LayoutGapDialogs)"},
    {"Mixer/MixerColumnHeader.h:kPartGap", "1 px seam in a fixed-height column: the least that is not touching"},
    {"Mixer/MixerSections/MixerSectionLayout.h:kMeterRingClearance", "ring clearance round the meter"},
    {"Mixer/MixerSections/MixerSectionLayout.h:kPartGap",
     "1 px seam in a fixed-height column: the least that is not touching"},
    {"Mixer/MixerSections/MixerSectionLayout.h:kValueFieldTopGap",
     "1 px seam in a fixed-height column: the least that is not touching"},
    {"ModuleViews/CurveEditor/CurveEditorComponent.h:kMinLineGapPx", "grid line culling threshold"},
    {"ModuleViews/CurveEditor/CurveEditorPaint.cpp:kLabelGapPx", "grid label culling threshold"},
    {"ModuleViews/ModCurve/ModCurveRangeHandle.cpp:kTrackInset", "track inside the handle's glyph"},
    {"ModuleViews/MorphMap/MorphMap.cpp:kEdgeMargin", "room for a dot drawn on the map's edge"},
    {"ModuleViews/MorphMap/MorphMap.h:kDepthInset", "derived slider room"},
    {"ModuleViews/MorphMap/MorphMap.h:kDotRingGap", "ring round a map dot"},
    {"ModuleViews/ShapeEditor/ShapeDrawPenButton.h:kMinSidePad", "squeeze floor in a fixed-width row"},
    {"ModuleViews/StepGrid/StepGridModel.h:kChordPillGap", "pill drawn inside a step cell"},
    {"ModuleViews/StepGrid/StepGridModel.h:kStepRingInset", "ring inside a step cell"},
    {"PianoRoll/PianoRollComponent/PianoRollVelocity.cpp:kGroupContentInsetY", "content inside the group's hairline"},
    {"PianoRoll/PianoRollComponent/PianoRollVelocity.cpp:kGroupInsetY", "hairline inset of a group"},
    {"Theme/AppLookAndFeel/AlertIconBounds.h:kAlertSpacerLineHeight", "a line height, not a space"},
    {"Theme/AppLookAndFeel/AppLookAndFeelButtons.cpp:kRingGap", "ring clearance"},
    {"Theme/AppLookAndFeel/AppLookAndFeelSwitchToggle.cpp:kRingGap", "ring clearance"},
    {"Timeline/TimelineClipLaneArea/ClipFadeGainHandles.cpp:kEdgeMargin", "handle glyph inset and hit geometry"},
    {"Timeline/EditToolStrip.cpp:kDividerInset", "how far a divider line stops short"},
    {"Timeline/TimelineClipLaneArea/FolderRowPreview.cpp:kGap", "1 px seam"},
    {"Timeline/FrozenTrackLook.h:kHatchGap", "hatch line spacing"},
    {"Timeline/TimelineClipLaneArea/TimelineClipLaneFileDrop.cpp:kInset", "drop highlight outline inset"},
    {"Timeline/TimelineClipLaneArea/TimelineClipLaneLinkedClips.cpp:kLinkMarkInset", "glyph inset inside a clip"},
    {"Timeline/TimelineClockLabels.cpp:kClockLabelPadPx", "in line with the bar numbers it takes the place of"},
    {"Timeline/TimelineRulerTempo.cpp:kRampGlyphInset", "glyph inset"},
};

// Every matching constant under Source/UI with an odd whole value, keyed as above.
std::set<std::string> oddSpacingConstants() {
    static const std::regex pattern(
        R"(constexpr (?:int|float) (k\w*(?:Gap|Pad|Padding|Inset|Margin|Clear|Clearance|Spacing|Space|Gutter)\w*) = [0-9]*[13579](?:\.0f)?;)");
    const std::string root = "Source/UI/";
    std::set<std::string> found;
    for (const auto& [file, text] : synth::test::source_scan::sourceTexts()) {
        if (file.rfind(root, 0) != 0 || !synth::test::source_scan::mentionsAny(text, {"constexpr"}))
            continue;
        for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it)
            found.insert(file.substr(root.size()) + ":" + (*it)[1].str());
    }
    return found;
}

} // namespace

TEST(EvenSpacingScan, EverySpacingConstantIsEvenOrListedWithAReason) {
    const auto found = oddSpacingConstants();
    for (const auto& key : found)
        EXPECT_TRUE(kOddAllowed.count(key) > 0)
            << "odd spacing constant Source/UI/" << key << ": use an even value, or list it with why it is not a gap";
    for (const auto& [key, reason] : kOddAllowed)
        EXPECT_TRUE(found.count(key) > 0) << "stale entry (no odd constant there any more): " << key;
}
