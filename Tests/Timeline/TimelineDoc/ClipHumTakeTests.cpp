// Concern: the take a MIDI clip keeps: saved and reopened, carried by copies of the clip, dropped when the clip is cut,
// joined or trimmed, and never trusted from a file.
#include "Timeline/Melody/HumTake.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

#include <gtest/gtest.h>

using synth::ClipId;
using synth::TimelineDoc;

namespace {

synth::melody::HumTake someTake() {
    synth::melody::HumTake take;
    take.notes = {{0.0, 0.5, 60.3f, -20.0f}, {0.6, 1.1, 62.3f, -18.5f}};
    take.secondsPerBeat = 0.5;
    take.lengthBeats = 8.0;
    take.settings.cleanUp = true;
    take.settings.gridAmount = 0.6;
    take.settings.key = synth::MusicalScale{2, 0x5AD};
    return take;
}

std::shared_ptr<const synth::melody::HumTake> shared(synth::melody::HumTake take) {
    return std::make_shared<const synth::melody::HumTake>(std::move(take));
}

struct TakeDoc {
    TimelineDoc doc;
    synth::TrackId track = doc.addTrack(synth::TrackKind::Midi, "Hum");
    ClipId clip = doc.addClip(track, 0.0, 8.0, "Melody");
    TakeDoc() { EXPECT_TRUE(doc.setClipHumTake(clip, shared(someTake()))); }
};

juce::var reparsed(const juce::var& state) { return juce::JSON::parse(juce::JSON::toString(state)); }

juce::DynamicObject& firstClipObject(const juce::var& state) {
    const auto& track = state.getProperty("tracks", {}).getArray()->getReference(0);
    return *track.getProperty("clips", {}).getArray()->getReference(0).getDynamicObject();
}

} // namespace

TEST(ClipHumTake, SurvivesSaveAndReopen) {
    TakeDoc t;
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(reparsed(t.doc.toVar())));
    ASSERT_TRUE(loaded.getTracks()[0].clips[0].humTake != nullptr);
    EXPECT_TRUE(*loaded.getTracks()[0].clips[0].humTake == someTake());
}

TEST(ClipHumTake, AClipWithNoTakeSavesAndLoadsAsBefore) {
    TakeDoc t;
    ASSERT_TRUE(t.doc.setClipHumTake(t.clip, nullptr));
    const auto state = t.doc.toVar();
    EXPECT_FALSE(firstClipObject(state).hasProperty("humTake"));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(reparsed(state)));
    EXPECT_FALSE(loaded.getTracks()[0].clips[0].humTake != nullptr);
}

TEST(ClipHumTake, AMalformedBlockIsDroppedAndTheClipStillLoads) {
    const std::vector<std::pair<juce::String, juce::var>> bad{
        {"notes", "none"},
        {"notes", juce::Array<juce::var>{}},
        {"notes", juce::Array<juce::var>{juce::var(juce::Array<juce::var>{0.0, 0.5, 60.0})}},
        {"notes", juce::Array<juce::var>{juce::var(juce::Array<juce::var>{0.0, 0.5, "60", -20.0})}},
        {"notes", juce::Array<juce::var>{juce::var(juce::Array<juce::var>{0.5, 0.0, 60.0, -20.0})}},
        {"notes", juce::Array<juce::var>{juce::var(juce::Array<juce::var>{0.0, 0.5, 400.0, -20.0})}},
        {"notes", juce::Array<juce::var>{juce::var(juce::Array<juce::var>{0.0, 1.0e12, 60.0, -20.0})}},
        {"secondsPerBeat", 0.0},
        {"lengthBeats", -1.0},
        {"settings", juce::var()},
    };
    for (const auto& [key, value] : bad) {
        TakeDoc t;
        const auto state = reparsed(t.doc.toVar());
        firstClipObject(state).getProperty("humTake").getDynamicObject()->setProperty(key, value);
        TimelineDoc loaded;
        ASSERT_TRUE(loaded.fromVar(state)) << key;
        EXPECT_FALSE(loaded.getTracks()[0].clips[0].humTake != nullptr) << key << " " << value.toString();
    }
}

TEST(ClipHumTake, TheSetterRefusesATakeThatCouldNotBeSaved) {
    TakeDoc t;
    auto take = someTake();
    take.settings.gridBeats = 0.0;
    EXPECT_FALSE(t.doc.setClipHumTake(t.clip, shared(take)));
    ASSERT_TRUE(t.doc.setClipAsset(t.clip, "Audio/a.wav", 0.0));
    EXPECT_FALSE(t.doc.getTracks()[0].clips[0].humTake != nullptr) << "an audio clip keeps no take";
    EXPECT_FALSE(t.doc.setClipHumTake(t.clip, shared(someTake())));
}

TEST(ClipHumTake, CopiesOfTheClipKeepItAndCuttingDropsIt) {
    TakeDoc t;
    const auto copy = t.doc.duplicateClip(t.clip);
    const auto linked = t.doc.duplicateClipLinked(t.clip);
    for (const auto& clip : t.doc.getTracks()[0].clips)
        EXPECT_TRUE(clip.humTake != nullptr);
    ASSERT_TRUE(copy.isValid() && linked.isValid());

    TakeDoc split;
    ASSERT_TRUE(split.doc.splitClip(split.clip, 4.0).first.isValid());
    for (const auto& clip : split.doc.getTracks()[0].clips)
        EXPECT_FALSE(clip.humTake != nullptr);

    TakeDoc joined;
    const auto next = joined.doc.addClip(joined.track, 8.0, 4.0, "Next");
    ASSERT_TRUE(joined.doc.joinClips(joined.clip, next));
    EXPECT_FALSE(joined.doc.getTracks()[0].clips[0].humTake != nullptr);

    TakeDoc trimmed;
    ASSERT_TRUE(trimmed.doc.trimClipStart(trimmed.clip, 1.0, 0.5));
    EXPECT_FALSE(trimmed.doc.getTracks()[0].clips[0].humTake != nullptr);
}

TEST(ClipHumTake, HeardTimesSurviveSaveAndReopen) {
    TakeDoc t;
    auto take = someTake();
    take.heard = {{0.0, 1.0}, {1.2, 2.2}};
    ASSERT_TRUE(t.doc.setClipHumTake(t.clip, shared(take)));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(reparsed(t.doc.toVar())));
    ASSERT_TRUE(loaded.getTracks()[0].clips[0].humTake != nullptr);
    EXPECT_TRUE(*loaded.getTracks()[0].clips[0].humTake == take);
    EXPECT_FALSE(*loaded.getTracks()[0].clips[0].humTake == someTake());
}

TEST(ClipHumTake, ATakeWithoutHeardTimesSavesNone) {
    TakeDoc t;
    const auto state = t.doc.toVar();
    EXPECT_FALSE(firstClipObject(state).getProperty("humTake").getDynamicObject()->hasProperty("heard"));
}

TEST(ClipHumTake, MalformedHeardTimesDropTheTake) {
    const auto span = [](juce::var a, juce::var b) { return juce::var(juce::Array<juce::var>{a, b}); };
    const std::vector<juce::var> bad{
        "none",
        juce::Array<juce::var>{span(0.0, 1.0)},                    // one for two notes
        juce::Array<juce::var>{span(0.0, 1.0), span(2.0, 1.0)},    // backwards
        juce::Array<juce::var>{span(0.0, 1.0), span(1.0, "2")},    // not a number
        juce::Array<juce::var>{span(0.0, 1.0), span(1.0, 1.0e12)}, // out of range
    };
    for (const auto& value : bad) {
        TakeDoc t;
        const auto state = reparsed(t.doc.toVar());
        firstClipObject(state).getProperty("humTake").getDynamicObject()->setProperty("heard", value);
        TimelineDoc loaded;
        ASSERT_TRUE(loaded.fromVar(state));
        EXPECT_FALSE(loaded.getTracks()[0].clips[0].humTake != nullptr) << value.toString();
    }
}
