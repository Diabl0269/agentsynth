// The app's own count of the free retries an account used today (FreeRetryCount.h): per account, per UTC day, kept
// across a restart.
#include "UI/Assistant/AIChatComponent/FreeRetryCount.h"
#include <gtest/gtest.h>

using synth::FreeRetryCount;

TEST(FreeRetryCountTests, CountsPerAccountAndDayAndSurvivesARestart) {
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("free-retries-" + juce::Uuid().toString() + ".xml");
    constexpr juce::int64 day = 24LL * 60 * 60 * 1000;
    const juce::int64 noon = 20000 * day + day / 2;
    {
        juce::PropertiesFile settings(file, {});
        EXPECT_EQ(FreeRetryCount::usedToday(&settings, "jane@example.com", noon), 0);
        FreeRetryCount::add(&settings, "jane@example.com", noon);
        FreeRetryCount::add(&settings, "Jane@Example.com ", noon + 1000);
        EXPECT_EQ(FreeRetryCount::usedToday(&settings, "sam@example.com", noon), 0);
    }
    juce::PropertiesFile again(file, {});
    EXPECT_EQ(FreeRetryCount::usedToday(&again, "jane@example.com", noon), 2);
    EXPECT_EQ(FreeRetryCount::usedToday(&again, "jane@example.com", noon + day), 0) << "a new UTC day is a new five";
    EXPECT_FALSE(file.loadFileAsString().contains("jane")) << "the address itself is not written";
    EXPECT_EQ(FreeRetryCount::usedToday(nullptr, "jane@example.com", noon), 0);
    FreeRetryCount::add(nullptr, "jane@example.com", noon);
    file.deleteFile();
}
