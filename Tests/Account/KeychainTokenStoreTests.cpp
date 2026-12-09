#include <juce_core/juce_core.h>

#if JUCE_MAC

#include "Auth/KeychainTokenStore.h"
#include "Branding.h"
#include <Security/Security.h>
#include <gtest/gtest.h>

namespace {
// Derived the same way KeychainTokenStore's default constructor builds the production service
// string (Branding.h's bundle id + ".refreshtoken"), with a ".test" suffix appended so this can
// never collide with — or clobber — a real user's stored token on the machine running these
// tests, and so a future bundle-id rename can't silently decouple this from production naming.
//
// Each test gets its own item (the test's name is appended): CI runs the suite as concurrent shards
// sharing one login keychain, and with one shared item another shard's save or clear landed between
// a test's two saves and made "updated in place" read as "re-created".
// One id per process: the same test runs in every concurrent suite on the machine, and they share the login keychain.
const juce::String& processSuffix() {
    static const juce::String suffix = juce::Uuid().toDashedString().substring(0, 8);
    return suffix;
}

juce::String testService() {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    return juce::String(synth::branding::kBundleIdentifier) + ".refreshtoken.test." + processSuffix() + "." +
           (info != nullptr ? juce::String(info->name()) : juce::String("none"));
}
} // namespace

namespace {
// The Keychain item's creation date, as seconds since 1970, or -1 when no item matches.
double storedItemCreationSeconds() {
    CFStringRef service = testService().toCFString();
    CFMutableDictionaryRef query = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                             &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, service);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);
    CFTypeRef result = nullptr;
    double seconds = -1.0;
    if (SecItemCopyMatching(query, &result) == errSecSuccess && result != nullptr) {
        auto date =
            static_cast<CFDateRef>(CFDictionaryGetValue(static_cast<CFDictionaryRef>(result), kSecAttrCreationDate));
        if (date != nullptr)
            seconds = CFDateGetAbsoluteTime(date);
        CFRelease(result);
    }
    CFRelease(query);
    CFRelease(service);
    return seconds;
}
} // namespace

namespace {
// What a Keychain lookup of this service says without reading the secret (attributes only, so it never
// prompts): errSecSuccess when an item is still stored, errSecItemNotFound when none is.
OSStatus lookupStatus(const juce::String& service) {
    CFStringRef serviceRef = service.toCFString();
    CFMutableDictionaryRef query = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                             &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, serviceRef);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(query, &result);
    if (result != nullptr)
        CFRelease(result);
    CFRelease(query);
    CFRelease(serviceRef);
    return status;
}

OSStatus rawDeleteStatus(const juce::String& service) {
    CFStringRef serviceRef = service.toCFString();
    CFMutableDictionaryRef query = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                             &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, serviceRef);
    const OSStatus status = SecItemDelete(query);
    CFRelease(query);
    CFRelease(serviceRef);
    return status;
}

// Every service name in the login keychain that this process's tests created (".refreshtoken.test.<this
// process's id>." prefix). Attributes only, so it never prompts.
juce::StringArray survivingServicesOfThisProcess() {
    juce::StringArray found;
    CFMutableDictionaryRef query = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                             &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitAll);
    CFTypeRef result = nullptr;
    if (SecItemCopyMatching(query, &result) == errSecSuccess && result != nullptr) {
        const juce::String prefix =
            juce::String(synth::branding::kBundleIdentifier) + ".refreshtoken.test." + processSuffix() + ".";
        auto* items = static_cast<CFArrayRef>(result);
        for (CFIndex i = 0; i < CFArrayGetCount(items); ++i) {
            auto* item = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(items, i));
            auto* service = static_cast<CFStringRef>(CFDictionaryGetValue(item, kSecAttrService));
            if (service != nullptr && juce::String::fromCFString(service).startsWith(prefix))
                found.add(juce::String::fromCFString(service));
        }
        CFRelease(result);
    }
    CFRelease(query);
    return found;
}

// Fails the run when any "refreshtoken.test.*" item this process made is still in the login keychain
// after the last test. A later build cannot delete an item an earlier build made (the OS refuses, status -25244), so a
// leak is permanent: it has to be caught in the run that makes it.
class RefreshTokenTestItemsGuard : public ::testing::Environment {
public:
    void TearDown() override {
        for (const auto& service : survivingServicesOfThisProcess()) {
            ADD_FAILURE() << "Keychain item left behind by the tests: " << service << " (raw SecItemDelete status "
                          << rawDeleteStatus(service) << ")";
        }
    }
};

[[maybe_unused]] const auto* const refreshTokenGuard =
    ::testing::AddGlobalTestEnvironment(new RefreshTokenTestItemsGuard);
} // namespace

class KeychainTokenStoreTest : public ::testing::Test {
protected:
    void TearDown() override {
        // Always clears, even after a failed assertion, so a broken test run never leaves a
        // stray Keychain item behind on the dev machine, and says so when the delete did not take.
        synth::KeychainTokenStore store{testService()};
        store.clear();
        if (lookupStatus(testService()) == errSecSuccess) {
            const OSStatus deleteStatus = rawDeleteStatus(testService());
            ADD_FAILURE() << "clear() left the Keychain item " << testService() << " behind; a direct delete says "
                          << deleteStatus;
        }
    }
};

TEST_F(KeychainTokenStoreTest, LoadWithNothingStoredReturnsEmptyString) {
    synth::KeychainTokenStore store{testService()};
    store.clear(); // in case a previous crashed run left something behind
    EXPECT_TRUE(store.load().isEmpty());
}

TEST_F(KeychainTokenStoreTest, SaveThenLoadRoundTrips) {
    synth::KeychainTokenStore store{testService()};

    ASSERT_TRUE(store.save("test-refresh-token-abc123"));
    EXPECT_EQ(store.load(), juce::String("test-refresh-token-abc123"));
}

TEST_F(KeychainTokenStoreTest, SaveTwiceReplacesThePreviousValue) {
    synth::KeychainTokenStore store{testService()};

    ASSERT_TRUE(store.save("first-token"));
    ASSERT_TRUE(store.save("second-token"));
    EXPECT_EQ(store.load(), juce::String("second-token"));
}

TEST_F(KeychainTokenStoreTest, ClearRemovesTheStoredValue) {
    synth::KeychainTokenStore store{testService()};

    ASSERT_TRUE(store.save("to-be-cleared"));
    ASSERT_FALSE(store.load().isEmpty());

    store.clear();
    EXPECT_TRUE(store.load().isEmpty());
}

// Saving must update the one item in place. Delete + add re-created it on every save, and a build
// whose code signature differs from the item's creator is prompted for (or refused) that delete.
TEST_F(KeychainTokenStoreTest, SavingAgainUpdatesTheSameItemInsteadOfReplacingIt) {
    synth::KeychainTokenStore store{testService()};
    ASSERT_TRUE(store.save("first-token"));
    const double created = storedItemCreationSeconds();
    ASSERT_GT(created, 0.0);

    juce::Thread::sleep(1100); // creation dates have one-second resolution
    ASSERT_TRUE(store.save("second-token"));

    EXPECT_EQ(storedItemCreationSeconds(), created);
}

TEST_F(KeychainTokenStoreTest, AFreshStoreSeesWhatAnotherStoreSaved) {
    {
        synth::KeychainTokenStore writer{testService()};
        ASSERT_TRUE(writer.save("persisted-token"));
    }
    synth::KeychainTokenStore reader{testService()};
    EXPECT_EQ(reader.load(), juce::String("persisted-token"));
}

// load() reads the Keychain once per process: every read can raise a permission prompt, so a value
// changed behind the store's back is deliberately not re-read.
TEST_F(KeychainTokenStoreTest, LoadReadsTheKeychainOnlyOncePerStore) {
    synth::KeychainTokenStore store{testService()};
    store.clear();
    ASSERT_TRUE(store.save("cached-token"));

    synth::KeychainTokenStore other{testService()};
    ASSERT_TRUE(other.save("changed-behind-back"));

    EXPECT_EQ(store.load(), juce::String("cached-token"));
}

TEST_F(KeychainTokenStoreTest, SavingAnUnchangedTokenSucceeds) {
    synth::KeychainTokenStore store{testService()};
    ASSERT_TRUE(store.save("same-token"));
    EXPECT_TRUE(store.save("same-token"));
    EXPECT_EQ(store.load(), juce::String("same-token"));
}

#endif // JUCE_MAC

#if JUCE_WINDOWS

#include "Auth/KeychainTokenStore.h"
#include "Branding.h"
#include <gtest/gtest.h>

namespace {
// A per-test service name ending in ".test.<TestName>", so a run can never touch the real
// credential and concurrent test shards never share one entry in the Credential Manager.
// One id per process: the same test runs in every concurrent suite on the machine, and they share the login keychain.
const juce::String& processSuffix() {
    static const juce::String suffix = juce::Uuid().toDashedString().substring(0, 8);
    return suffix;
}

juce::String testService() {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    return juce::String(synth::branding::kBundleIdentifier) + ".refreshtoken.test." + processSuffix() + "." +
           (info != nullptr ? juce::String(info->name()) : juce::String("none"));
}
} // namespace

class WindowsCredentialStoreTest : public ::testing::Test {
protected:
    void TearDown() override {
        synth::KeychainTokenStore store{testService()};
        store.clear();
    }
};

TEST_F(WindowsCredentialStoreTest, LoadWithNothingStoredReturnsEmptyString) {
    synth::KeychainTokenStore store{testService()};
    store.clear();
    EXPECT_TRUE(store.load().isEmpty());
}

TEST_F(WindowsCredentialStoreTest, SaveThenLoadRoundTrips) {
    synth::KeychainTokenStore store{testService()};
    ASSERT_TRUE(store.save("test-refresh-token-abc123"));
    EXPECT_EQ(store.load(), juce::String("test-refresh-token-abc123"));
}

TEST_F(WindowsCredentialStoreTest, SaveTwiceReplacesThePreviousValue) {
    synth::KeychainTokenStore store{testService()};
    ASSERT_TRUE(store.save("first-token"));
    ASSERT_TRUE(store.save("second-token"));
    EXPECT_EQ(store.load(), juce::String("second-token"));
}

TEST_F(WindowsCredentialStoreTest, ClearRemovesTheStoredValue) {
    synth::KeychainTokenStore store{testService()};
    ASSERT_TRUE(store.save("to-be-cleared"));
    store.clear();
    EXPECT_TRUE(store.load().isEmpty());
}

TEST_F(WindowsCredentialStoreTest, AFreshStoreSeesWhatAnotherStoreSaved) {
    {
        synth::KeychainTokenStore writer{testService()};
        ASSERT_TRUE(writer.save("persisted-token"));
    }
    synth::KeychainTokenStore reader{testService()};
    EXPECT_EQ(reader.load(), juce::String("persisted-token"));
}

#endif // JUCE_WINDOWS

// The service-name tests run on every platform, outside the guards above.
#include "Auth/KeychainTokenStore.h"
#include <gtest/gtest.h>

TEST(KeychainTokenStoreServiceNameTest, DevBuildUsesItsOwnServiceName) {
    const auto release = synth::KeychainTokenStore::serviceNameFor(false);
    const auto dev = synth::KeychainTokenStore::serviceNameFor(true);
    EXPECT_TRUE(release.endsWith(".refreshtoken"));
    EXPECT_FALSE(release.contains(".dev."));
    EXPECT_TRUE(dev.endsWith(".dev.refreshtoken"));
    EXPECT_NE(release, dev);
}

TEST(KeychainTokenStoreServiceNameTest, DefaultServiceNameFollowsTheBuildKind) {
    EXPECT_EQ(synth::KeychainTokenStore::defaultServiceName(),
              synth::KeychainTokenStore::serviceNameFor(synth::KeychainTokenStore::isDevKeychainBuild()));
}
