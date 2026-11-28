// ThemeSweepTooltipTests.cpp -- bug kind long-tooltip: a hover tip is a name and a few keys, never a how-to. Walks
// every component of the theme sweep's surfaces (every module card, every dialog) and fails a tooltip over kMaxTipChars
// that is not in the named allow-list. The full key lists live in the module help (docs/modules) and the accessible
// description. An earlier fix shortened one tip and built no guard; the same kind came back on the curve editor and the
// EQ curve and built this one (docs/layout/animation.md#tooltips).
#include "../../Layout/NativeWindowTestGuard.h"
#include "ThemeSweepSupport.h"
#include "ThemeSweepSurfaces.h"
#include "UI/Layout/PopupMotion.h"
#include <gtest/gtest.h>
#include <set>
#include <string>

using namespace synth::test::theme_sweep;

namespace {

constexpr int kMaxTipChars = 90;

// A tooltip that is allowed to run longer, matched by its opening words. This list only shrinks: never add to it,
// shorten the tip and move the words to the accessible description or the module help. What is left is not a sentence
// (a file path shown as the destination) or names each key as the user has bound it (the EQ window hint).
struct AllowedTip {
    const char* tipStart;
    const char* why;
};

const std::vector<AllowedTip> kAllowed = {
    {"Double-click the curve to add or r",
     "the EQ window hint: it names each key as the user has bound it (EQShortcuts test)"},
    {"/", "a file path shown as the destination, not a sentence"},
    {"C:\\", "a file path shown as the destination, not a sentence"},
};

void collect(juce::Component& component, const std::string& path,
             std::vector<std::pair<std::string, juce::String>>& out) {
    for (auto* child : component.getChildren()) {
        const auto name = child->getTitle().isNotEmpty() ? child->getTitle() : child->getName();
        const auto childPath = path + " > " + (name.isNotEmpty() ? name : juce::String("<unnamed>")).toStdString();
        if (auto* client = dynamic_cast<juce::TooltipClient*>(child)) {
            const auto tip = client->getTooltip();
            if (tip.length() > kMaxTipChars)
                out.emplace_back(childPath, tip);
        }
        collect(*child, childPath, out);
    }
}

bool allowed(const juce::String& tip, std::set<std::string>& used) {
    for (const auto& entry : kAllowed)
        if (tip.startsWith(entry.tipStart)) {
            used.insert(entry.tipStart);
            return true;
        }
    return false;
}

class ThemeSweepTooltips : public ::testing::Test {
protected:
    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        if (nativeWindowsAbortHere())
            GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
        juce::MessageManager::getInstance();
        wasEnabled_ = synth::ui::PopupMotion::isEnabled();
        synth::ui::PopupMotion::setEnabled(false);
    }
    void TearDown() override {
        synth::ui::deleteOpenModalDialogs();
        synth::ui::PopupMotion::setEnabled(wasEnabled_);
    }
    bool wasEnabled_ = true;
};

} // namespace

// A tooltip does not depend on the theme, so one theme is enough.
TEST(ThemeSweepTooltipsCards, NoCardComponentHasATooltipOverTheCap) {
    juce::MessageManager::getInstance();
    std::vector<std::pair<std::string, juce::String>> found;
    std::set<std::string> used;
    const auto names = moduleTypeNames();
    ASSERT_FALSE(names.empty());
    for (const auto& type : names) {
        std::string whyNot;
        auto rig = buildCard(type, whyNot);
        if (rig == nullptr) {
            ADD_FAILURE() << type << ": cannot be built (" << whyNot << ")";
            continue;
        }
        std::vector<std::pair<std::string, juce::String>> over;
        collect(rig->card(), "Card: " + type, over);
        for (auto& [path, tip] : over)
            if (!allowed(tip, used))
                found.emplace_back(path, tip);
    }
    for (const auto& [path, tip] : found)
        ADD_FAILURE() << path << ": a " << tip.length() << " character tooltip (cap " << kMaxTipChars << "): " << tip
                      << "\nShorten it to a name and two or three keys; the rest goes in the module help.";
}

TEST_F(ThemeSweepTooltips, NoDialogComponentHasATooltipOverTheCap) {
    std::vector<std::pair<std::string, juce::String>> found;
    std::set<std::string> used;
    int opened = 0;
    for (const auto& surface : dialogSurfaces()) {
        if (!surface.open)
            continue;
        SweepEnvironment env(sweepThemes().front());
        auto* window = surface.open(env);
        if (window == nullptr)
            continue;
        ++opened;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
        std::vector<std::pair<std::string, juce::String>> over;
        collect(*window, "Dialog: " + surface.name, over);
        for (auto& [path, tip] : over)
            if (!allowed(tip, used))
                found.emplace_back(path, tip);
    }
    EXPECT_GT(opened, 0);
    for (const auto& [path, tip] : found)
        ADD_FAILURE() << path << ": a " << tip.length() << " character tooltip (cap " << kMaxTipChars << "): " << tip
                      << "\nShorten it to a name and two or three keys; the rest goes in the module help.";
}

TEST(ThemeSweepTooltipsAllowList, EveryAllowedTipNamesItsReason) {
    for (const auto& entry : kAllowed)
        EXPECT_GT(std::string(entry.why).size(), 10u) << entry.tipStart;
}
