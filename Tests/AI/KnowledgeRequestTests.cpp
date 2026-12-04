// Concern: the Knowledge notes ride on a request as "tasteProfile" (patch.generate and project.generate) and are left
// out when there is nothing to send.
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AudioEngine/AudioEngine.h"
#include "RemoteProvider/RemoteProviderTestFixture.h"

namespace {

juce::var sendAndCaptureBody(const juce::StringArray* lines) {
    juce::String capturedBody;
    auto performer = [&](const juce::String&, const juce::StringPairArray&, const juce::String& jsonBody, int,
                         const std::atomic<bool>&) -> synth::RemoteProvider::HttpResult {
        capturedBody = jsonBody;
        return makeSuccess(R"({"data":{}})");
    };
    synth::RemoteProvider provider{kMockHost, performer};
    provider.setTestMode(true);
    if (lines != nullptr)
        provider.setTasteProfile(*lines);
    MockPromptCallback callback;
    provider.sendPrompt(
        {{"user", "hi"}}, [&callback](const synth::AIProvider::AIResponse& r) { callback(r); }, makeSchema());
    callback.getResult();
    provider.stopThread(5000);
    return juce::JSON::parse(capturedBody);
}

} // namespace

TEST_F(RemoteProviderTest, PatchGenerateCarriesTheKnowledgeLinesAsTasteProfile) {
    const juce::StringArray lines{"Slow, dark pads", "No distortion"};
    const auto body = sendAndCaptureBody(&lines);
    const auto* array = body.getProperty("tasteProfile", {}).getArray();
    ASSERT_NE(array, nullptr);
    ASSERT_EQ(array->size(), 2);
    EXPECT_EQ((*array)[0].toString(), "Slow, dark pads");
    EXPECT_EQ((*array)[1].toString(), "No distortion");
}

TEST_F(RemoteProviderTest, PatchGenerateLeavesTasteProfileOutWhenThereAreNoLines) {
    const juce::StringArray none;
    EXPECT_FALSE(sendAndCaptureBody(&none).hasProperty("tasteProfile"));
    EXPECT_FALSE(sendAndCaptureBody(nullptr).hasProperty("tasteProfile"));
}

TEST_F(RemoteProviderTest, TheLinesAreForOneRequestOnly) {
    juce::StringArray bodies;
    auto performer = [&](const juce::String&, const juce::StringPairArray&, const juce::String& jsonBody, int,
                         const std::atomic<bool>&) -> synth::RemoteProvider::HttpResult {
        bodies.add(jsonBody);
        return makeSuccess(R"({"data":{}})");
    };
    synth::RemoteProvider provider{kMockHost, performer};
    provider.setTestMode(true);
    provider.setTasteProfile({"one line"});
    for (int i = 0; i < 2; ++i) {
        MockPromptCallback callback;
        provider.sendPrompt(
            {{"user", "hi"}}, [&callback](const synth::AIProvider::AIResponse& r) { callback(r); }, makeSchema());
        callback.getResult();
    }
    provider.stopThread(5000);
    ASSERT_EQ(bodies.size(), 2);
    EXPECT_TRUE(juce::JSON::parse(bodies[0]).hasProperty("tasteProfile"));
    EXPECT_FALSE(juce::JSON::parse(bodies[1]).hasProperty("tasteProfile"));
}

TEST(KnowledgeProjectRequest, ProjectGenerateCarriesTasteProfileOnlyWhenThereAreLines) {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    synth::AIIntegrationService service{engine.getGraph()};
    EXPECT_FALSE(service.buildProjectRequestBody("make a beat").hasProperty("tasteProfile"));

    service.setKnowledgeSource([] { return juce::StringArray{"Slow, dark pads"}; });
    const auto body = service.buildProjectRequestBody("make a beat");
    const auto* array = body.getProperty("tasteProfile", {}).getArray();
    ASSERT_NE(array, nullptr);
    ASSERT_EQ(array->size(), 1);
    EXPECT_EQ((*array)[0].toString(), "Slow, dark pads");

    service.setKnowledgeSource([] { return juce::StringArray(); });
    EXPECT_FALSE(service.buildProjectRequestBody("make a beat").hasProperty("tasteProfile"));
}
