#include "../UniqueTempDir.h"
#include "UnhandledExceptionLog.h"
#include <gtest/gtest.h>
#include <juce_events/juce_events.h>
#include <mutex>
#include <new>
#include <stdexcept>
#include <system_error>
#include <thread>

// An exception escaping a message-thread callback used to abort with no message at all. These cover the
// record the app's unhandledException() override leaves behind so the next crash names its what().
TEST(UnhandledExceptionLogTest, DescriptionCarriesWhatAndTheCatchSite) {
    const std::out_of_range e("vector::_M_range_check");
    const auto text = synth::describeUnhandledException(&e, "/src/juce_MessageManager.cpp", 180);
    EXPECT_TRUE(text.contains("vector::_M_range_check"));
    EXPECT_TRUE(text.contains("juce_MessageManager.cpp:180"));
}

TEST(UnhandledExceptionLogTest, DescriptionNamesTheThreadItWasCaughtOn) {
    const std::runtime_error e("x");
    const auto onThisThread = synth::describeUnhandledException(&e, "a.cpp", 1);
    EXPECT_TRUE(onThisThread.contains(juce::MessageManager::existsAndIsCurrentThread() ? "on the message thread"
                                                                                       : "on thread"));

    juce::String fromWorker;
    std::thread worker([&] { fromWorker = synth::describeUnhandledException(&e, "a.cpp", 1); });
    worker.join();
    EXPECT_TRUE(fromWorker.contains("on thread unnamed"));
    EXPECT_FALSE(fromWorker.contains("message thread"));
}

TEST(UnhandledExceptionLogTest, NonStdThrowIsNamedUnknown) {
    EXPECT_TRUE(synth::describeUnhandledException(nullptr, "a.cpp", 1).contains("unknown exception"));
}

TEST(UnhandledExceptionLogTest, RecordAppendsOneRecordPerExceptionToTheFile) {
    const auto dir =
        synth::test::uniqueTempFile("UnhandledExceptionLogTest").getChildFile("run_" + juce::Uuid().toString());
    const auto log = dir.getChildFile("logs").getChildFile("unhandled-exceptions.log");

    const std::runtime_error first("boom one");
    synth::recordUnhandledException(log, &first, "x.cpp", 7);
    synth::recordUnhandledException(log, nullptr, "y.cpp", 9);

    // Each record starts with a time-stamped line; the throw-site block follows it.
    const auto text = log.loadFileAsString();
    int records = 0;
    for (const auto& line : juce::StringArray::fromLines(text.trim()))
        records += line.contains("Unhandled exception on") ? 1 : 0;
    EXPECT_EQ(records, 2);
    EXPECT_TRUE(text.contains("boom one"));
    EXPECT_TRUE(text.contains("unknown exception"));
    EXPECT_TRUE(text.contains("throw site"));
    dir.deleteRecursively();
}

TEST(UnhandledExceptionLogTest, RecordWithNoFileOnlyLogsAndDoesNotThrow) {
    const std::runtime_error e("no file");
    EXPECT_NO_THROW(synth::recordUnhandledException(juce::File(), &e, "z.cpp", 3));
}

#if JUCE_MAC
// The throw-site hook (libAgentSynthThrowSite) is linked into the test binary, so these see real recordings.
namespace synth::test {
__attribute__((noinline, used, visibility("default"))) void throwFromDistinctiveThrowSiteFunction(int which) {
    if (which >= 0)
        throw std::runtime_error("distinctive");
}

__attribute__((noinline, used, visibility("default"))) void lockDestroyedMutexFromDistinctiveFunction() {
    alignas(std::mutex) unsigned char storage[sizeof(std::mutex)];
    auto* m = new (storage) std::mutex();
    m->~mutex();
    m->lock();
}
} // namespace synth::test

TEST(UnhandledExceptionLogTest, ThrowSiteNamesTheThrowingFunction) {
    try {
        synth::test::throwFromDistinctiveThrowSiteFunction(1);
        FAIL();
    } catch (const std::exception& e) {
        EXPECT_TRUE(
            synth::describeThrowSite(synth::throwSiteFrames(&e)).contains("throwFromDistinctiveThrowSiteFunction"));
    }
}

TEST(UnhandledExceptionLogTest, ThrowSiteSeesThrowsInsideTheStandardLibrary) {
    try {
        synth::test::lockDestroyedMutexFromDistinctiveFunction();
        GTEST_SKIP() << "this libc++ does not throw on a destroyed mutex";
    } catch (const std::system_error& e) {
        EXPECT_TRUE(
            synth::describeThrowSite(synth::throwSiteFrames(&e)).contains("lockDestroyedMutexFromDistinctiveFunction"));
    }
}

TEST(UnhandledExceptionLogTest, AnEarlierExceptionIsNeverGivenTheLaterThrowSite) {
    std::exception_ptr first;
    try {
        synth::test::throwFromDistinctiveThrowSiteFunction(1);
    } catch (...) {
        first = std::current_exception();
    }
    try {
        synth::test::throwFromDistinctiveThrowSiteFunction(2);
    } catch (...) {
    }
    try {
        std::rethrow_exception(first);
    } catch (const std::exception& a) {
        EXPECT_TRUE(synth::throwSiteFrames(&a).empty());
    }
}
#endif

TEST(UnhandledExceptionLogTest, NoFramesIsSaidPlainly) {
    EXPECT_EQ(synth::describeThrowSite({}), juce::String("throw site: not recorded"));
}
