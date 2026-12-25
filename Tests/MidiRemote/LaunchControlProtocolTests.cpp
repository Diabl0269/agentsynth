// The Launch Control XL 3's bytes and what its DAW port decodes to
// (docs/control/midi-remote-launch-control-xl3.md#the-device, #lights-and-screen): the control numbers against the
// shipped template, the mode report, the colour and screen messages, and a renderer that sends only what changed.

#include "MidiRemote/ControllerTemplates.h"
#include "MidiRemote/Surface/LaunchControlRenderer.h"

#include <algorithm>
#include <gtest/gtest.h>
#include <vector>

using namespace synth;
using namespace synth::midi;
using Kind = LaunchControlJob::Kind;

namespace {

std::vector<int> bytesOf(const juce::MidiMessage& m) { return {m.getRawData(), m.getRawData() + m.getRawDataSize()}; }

std::vector<int> deviceSysex(std::vector<int> body, const char* text = "") {
    std::vector<int> bytes{0xF0, 0x00, 0x20, 0x29, 0x02, 0x15};
    bytes.insert(bytes.end(), body.begin(), body.end());
    for (; *text != 0; ++text)
        bytes.push_back(*text);
    bytes.push_back(0xF7);
    return bytes;
}

std::vector<SurfaceEvent> decode(LaunchControlSurface& surface, const juce::MidiMessage& m) {
    surface.decode(m);
    std::vector<SurfaceEvent> events;
    surface.drain([&](const SurfaceEvent& e) { events.push_back(e); });
    return events;
}

juce::MidiMessage cc(int channel, int number, int value) {
    return juce::MidiMessage::controllerEvent(channel, number, value);
}

class RecordingSink : public RemoteFeedbackSink {
public:
    void sendFeedback(const ControllerProfile::Input&, const juce::MidiMessage& m) override {
        sent.push_back(bytesOf(m));
    }
    bool has(const std::vector<int>& bytes) const { return std::find(sent.begin(), sent.end(), bytes) != sent.end(); }
    std::vector<std::vector<int>> sent;
};

LaunchControlJobs jobsWithOneChannel() {
    LaunchControlJobs jobs;
    auto& pan = jobs.controls[16];
    pan.kind = Kind::pan;
    pan.available = true;
    pan.value = 0.5f;
    pan.label = "Bass";
    pan.setting = "Pan";
    pan.valueText = "C";
    pan.colour = juce::Colour(0xff804020);
    auto& solo = jobs.controls[lcxl::kTopButton];
    solo.kind = Kind::solo;
    solo.available = true;
    solo.colour = juce::Colour(0xff804020);
    solo.litColour = juce::Colour(0xffFFD23D);
    return jobs;
}

} // namespace

TEST(MidiRemoteLaunchControl, EveryControlOfTheShippedTemplateHasAnIndexAndTheNumbersRoundTrip) {
    ControllerProfile profile;
    ASSERT_TRUE(loadControllerTemplate("template-novation-launch-control-xl-3", profile));
    std::vector<bool> seen(lcxl::kControlCount, false);
    for (const auto& control : profile.controls) {
        const int index = lcxl::indexOf(control.message);
        ASSERT_GE(index, 0) << control.name;
        EXPECT_FALSE(seen[(size_t)index]) << control.name;
        seen[(size_t)index] = true;
        EXPECT_TRUE(lcxl::specOf(index) == control.message) << control.name;
    }
    EXPECT_EQ(std::count(seen.begin(), seen.end(), true), lcxl::kControlCount);
}

TEST(MidiRemoteLaunchControl, IsRecognisedByItsHandshakeAndNotByItsName) {
    ControllerProfile profile;
    ASSERT_TRUE(loadControllerTemplate("template-novation-launch-control-xl-3", profile));
    EXPECT_FALSE(lcxl::isLaunchControl(profile)) << "no input yet: a virtual controller";
    profile.input.identifier = "lcxl3";
    EXPECT_TRUE(lcxl::isLaunchControl(profile));
    profile.name = "My box";
    EXPECT_TRUE(lcxl::isLaunchControl(profile));
    profile.handshake.openMessage.clear();
    EXPECT_FALSE(lcxl::isLaunchControl(profile));
}

TEST(MidiRemoteLaunchControl, DecodesKnobsFadersButtonsAndShift) {
    LaunchControlSurface surface;
    auto events = decode(surface, cc(16, 13, 64));
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].kind, SurfaceEventKind::knob);
    EXPECT_EQ(events[0].index, 0);
    EXPECT_EQ(events[0].value, 64);

    events = decode(surface, cc(16, 12, 127));
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].kind, SurfaceEventKind::fader);
    EXPECT_EQ(events[0].index, 7);

    events = decode(surface, cc(1, 103, 127));
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].kind, SurfaceEventKind::button);
    EXPECT_EQ(events[0].index, 103);
    EXPECT_EQ(events[0].value, 1);

    events = decode(surface, cc(7, 63, 127));
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].index, lcxl::kShiftCc);

    EXPECT_TRUE(decode(surface, cc(16, 90, 1)).empty());
    EXPECT_TRUE(decode(surface, juce::MidiMessage::noteOn(1, 37, (juce::uint8)127)).empty());
}

TEST(MidiRemoteLaunchControl, TheModeReportSetsTheModeAndACustomModeSilencesTheRest) {
    LaunchControlSurface surface;
    for (const int custom : {6, 9, 18, 29}) {
        ASSERT_EQ(decode(surface, cc(7, 30, custom)).size(), 1u);
        EXPECT_FALSE(surface.jobsActive()) << custom;
        EXPECT_TRUE(decode(surface, cc(16, 5, 100)).empty()) << custom;
    }
    ASSERT_EQ(decode(surface, cc(7, 30, 2)).size(), 1u);
    EXPECT_TRUE(surface.jobsActive());
    EXPECT_EQ(LaunchControlSurface::modeFromDevice(1), LaunchControlMode::mixer);
    EXPECT_EQ(LaunchControlSurface::modeFromDevice(2), LaunchControlMode::control);
    EXPECT_TRUE(surface.isDeviceMessage(cc(7, 30, 1))) << "a learn must never bind the mode switch";
    EXPECT_FALSE(surface.isDeviceMessage(cc(1, 37, 127)));
}

TEST(MidiRemoteLaunchControl, TheMessagesMatchTheProgrammersGuide) {
    EXPECT_EQ(bytesOf(lcxl::selectMode(1)), (std::vector<int>{0xB6, 30, 1}));
    EXPECT_EQ(bytesOf(lcxl::light(lcxl::kTopButton, juce::Colour(0xffFF8000))),
              deviceSysex({0x01, 0x53, 37, 127, 64, 0}));
    EXPECT_EQ(bytesOf(lcxl::knobPosition(0, 200)), (std::vector<int>{0xBF, 13, 127}));
    EXPECT_EQ(bytesOf(lcxl::displayText(0x35, 1, "Bass")), deviceSysex({0x06, 0x35, 1}, "Bass"));
    EXPECT_EQ(bytesOf(lcxl::configureDisplay(0x36, 2, false)), deviceSysex({0x04, 0x36, 2}));
    EXPECT_EQ(bytesOf(lcxl::showDisplay(0x36)), deviceSysex({0x04, 0x36, 0x7F}));
}

TEST(MidiRemoteLaunchControl, ScreenTextIsPlainAsciiAndFitsTheScreen) {
    EXPECT_EQ(lcxl::toScreenText(juce::String(juce::CharPointer_UTF8("\xc3\x89t\xc3\xa9 \xc5\x81")).trim()), "Ete L");
    EXPECT_EQ(lcxl::toScreenText(juce::String(juce::CharPointer_UTF8("\xe9\xbc\x93 Kick"))), "Kick");
    EXPECT_LE(lcxl::toScreenText(juce::String::repeatedString("long name ", 9)).length(), lcxl::kScreenTextLength);
}

TEST(MidiRemoteLaunchControl, PanCentreIsAKnobPositionOfItsOwn) {
    LaunchControlJob pan;
    pan.kind = Kind::pan;
    pan.value = 0.5f;
    EXPECT_EQ(knobPositionOf(pan), 64);
    EXPECT_FLOAT_EQ(knobValueFrom(Kind::pan, 64), 0.5f);
    for (int v = 0; v < 128; ++v)
        for (const auto kind : {Kind::pan, Kind::send}) {
            LaunchControlJob job;
            job.kind = kind;
            job.value = knobValueFrom(kind, v);
            EXPECT_EQ(knobPositionOf(job), v);
        }
}

TEST(MidiRemoteLaunchControl, RendererSendsLightsPositionsAndTextOnceThenOnlyWhatChanged) {
    RecordingSink sink;
    LaunchControlRenderer renderer(sink, {"out", "out"});
    auto jobs = jobsWithOneChannel();
    renderer.start(LaunchControlMode::mixer);
    EXPECT_TRUE(sink.has({0xB6, 30, 1}));
    renderer.render(jobs, {});
    EXPECT_TRUE(sink.has(deviceSysex({0x01, 0x53, 29, 64, 32, 16}))) << "the pan knob wears the channel's colour";
    EXPECT_TRUE(sink.has({0xBF, 29, 64}));
    EXPECT_TRUE(sink.has(deviceSysex({0x06, 29, 0}, "Bass")));
    EXPECT_TRUE(sink.has(deviceSysex({0x06, 29, 2}, "C")));
    for (const auto& m : sink.sent)
        EXPECT_NE(m[0], 0xB0) << "a value on a button's own channel would be read as a palette colour";

    sink.sent.clear();
    renderer.render(jobs, {});
    EXPECT_TRUE(sink.sent.empty());

    jobs.controls[lcxl::kTopButton].lit = true;
    renderer.render(jobs, {});
    EXPECT_EQ(sink.sent, (std::vector<std::vector<int>>{deviceSysex({0x01, 0x53, 37, 127, 105, 30})}));
}

TEST(MidiRemoteLaunchControl, RendererLeavesAHeldKnobAnOwnControlAndACustomModeAlone) {
    RecordingSink sink;
    LaunchControlRenderer renderer(sink, {"out", "out"});
    auto jobs = jobsWithOneChannel();
    renderer.render(jobs, {});
    sink.sent.clear();

    jobs.controls[16].value = 1.0f;
    LaunchControlRenderer::HeldKnobs held;
    held.set(16);
    renderer.render(jobs, held);
    EXPECT_TRUE(sink.sent.empty());
    renderer.render(jobs, {});
    EXPECT_TRUE(sink.has({0xBF, 29, 127})) << "let go: the ring catches up";

    sink.sent.clear();
    jobs.controls[16].own = true;
    jobs.controls[16].value = 0.0f;
    renderer.render(jobs, {});
    EXPECT_TRUE(sink.sent.empty()) << "the engine echoes an own control's position";

    jobs.mode = LaunchControlMode::custom;
    jobs.controls = {};
    renderer.render(jobs, {});
    EXPECT_TRUE(sink.sent.empty());
}
