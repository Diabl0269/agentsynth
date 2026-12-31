# Copying a sequencer card's pattern into a timeline clip and back: the conversions, what they leave out, and where the
# clip goes. Part of Core; its own list so the root file stays under the line cap.
target_sources(Core PRIVATE
    Source/Timeline/PatternCopy/ClipPlacing.cpp
    Source/Timeline/PatternCopy/ClipPlacing.h
    Source/Timeline/PatternCopy/ClipToStepPattern.cpp
    Source/Timeline/PatternCopy/ClipToStepPattern.h
    Source/Timeline/PatternCopy/DrumPatternCopy.cpp
    Source/Timeline/PatternCopy/DrumPatternCopy.h
    Source/Timeline/PatternCopy/PatternCopyReport.cpp
    Source/Timeline/PatternCopy/PatternCopyReport.h
    Source/Timeline/PatternCopy/StepLengths.h
    Source/Timeline/PatternCopy/StepPatternToClip.cpp
    Source/Timeline/PatternCopy/StepPatternToClip.h
)
