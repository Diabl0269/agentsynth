// SamplerRegionUpgrade.cpp -- the revision 5 Sampler default, kept to tell a card the user never rearranged (which
// takes today's default) from one they did (which keeps its controls; Start and End are ignored there, as the handles
// on the wave edit them).
#include "UI/Graph/CardBody/DefaultLayouts/SamplerRegionUpgrade.h"
#include "UI/Graph/CardBody/DefaultLayouts/DefaultCardLayoutsFamilies.h"

namespace synth {

namespace {

using namespace cardlayout;

std::vector<CardSection> revisionFiveSections() {
    const juce::StringArray sampled{"Sample", "Granular"};
    const juce::StringArray instrument{"Instrument"};
    const juce::StringArray granular{"Granular"};
    return {modeRow({param("playMode", CardWidget::Segmented), showWhen(param("loop"), "playMode", sampled),
                     showWhen(param("releaseSound"), "playMode", instrument),
                     showWhen(param("reverse"), "playMode", sampled), showWhen(param("mono"), "playMode", instrument),
                     dimUnless(param("chords"), "playMode", granular)}),
            lane("pitch", "Pitch",
                 {param("pitch"), showWhen(param("rootNote"), "playMode", sampled),
                  showWhen(param("glide"), "playMode", instrument), param("fine"),
                  labelled(dimUnless(param("pitchSpread"), "playMode", granular), "Spread")}),
            lane("shape", "Shape",
                 {showWhen(param("grainSize"), "playMode", sampled), showWhen(param("tone"), "playMode", instrument),
                  showWhen(param("density"), "playMode", sampled), showWhen(param("feel"), "playMode", instrument),
                  showWhen(param("spray"), "playMode", sampled), showWhen(param("voices"), "playMode", instrument),
                  dimUnless(param("scan"), "playMode", granular)}),
            lane("time", "Time",
                 {showWhen(param("start"), "playMode", sampled), showWhen(param("attack"), "playMode", instrument),
                  showWhen(param("end"), "playMode", sampled), showWhen(param("release"), "playMode", instrument)}),
            outLane({param("level")})};
}

} // namespace

CardLayout upgradeSamplerRegionKnobs(CardLayout layout, const CardLayout& current, int revision) {
    if (!layout.basedOn.has_value() || *layout.basedOn != "Sampler@5")
        return layout;
    layout.basedOn = "Sampler@" + juce::String(revision);
    if (layout.widthStep == 2.0)
        layout.widthStep = 1.5;
    if (layout.sections == revisionFiveSections())
        layout.sections = current.sections;
    return layout;
}

} // namespace synth
