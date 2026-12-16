// AIChatPanelAccountPlacementTests.cpp
// Where sign-in, Upgrade, the email and Sign out sit in the AI panel: one Sign in control (the title bar's pill), the
// Upgrade link in the Use Knowledge row, the email and Sign out in the pie's card, no model box in hosted mode. Also
// the Knowledge button's own glyph.

#include "../../../TestWait.h"
#include "../../Accessibility/TabOrderHelpers.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AI/AccountUsage.h"
#include "AIChatComponentSignInRig.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include "UI/Assistant/AIChatComponent/UsageCard.h"
#include "UI/Theme/BuiltInThemes.h"

namespace {

juce::Component* byId(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = byId(*child, id))
            return found;
    return nullptr;
}

int signInControls(juce::Component& c) {
    int n = 0;
    if (auto* button = dynamic_cast<juce::Button*>(&c))
        n += button->isVisible() && (button->getButtonText() == "Sign in" || button->getTitle() == "Sign in") ? 1 : 0;
    for (auto* child : c.getChildren())
        if (child->isVisible())
            n += signInControls(*child);
    return n;
}

std::unique_ptr<synth::InMemoryTokenStore> storedToken(bool signedIn) {
    auto store = std::make_unique<synth::InMemoryTokenStore>();
    if (signedIn)
        store->save("stored");
    return store;
}

struct PanelRig : plan_rig::PlanRig {
    explicit PanelRig(const juce::String& plan = {}, bool hosted = true)
        : PlanRig(hosted)
        , account("http://mock-host:8787", ai_chat_sign_in::makeSignInPerformer(plan.isEmpty() ? "free" : plan),
                  storedToken(plan.isNotEmpty())) {
        chat->setSize(300, 700);
        chat->setAccountService(&account);
        if (plan.isNotEmpty())
            ai_chat_sign_in::signInWithPlan(account, plan);
        chat->resized();
    }
    ~PanelRig() { chat->setAccountService(nullptr); }
    juce::Component& get(const juce::String& id) {
        auto* c = byId(*chat, id);
        jassert(c != nullptr);
        return *c;
    }
    synth::AccountService account;
};

} // namespace

TEST_F(AIChatComponentTest, SignedOutThePanelHasOneSignInControl) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig;
    EXPECT_EQ(signInControls(*rig.chat), 1);
}

TEST_F(AIChatComponentTest, UpgradeSitsInTheUseKnowledgeRowAndTabsBetweenTheTitleBarAndTheSwitch) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig;
    auto& upgrade = rig.get("aiUpgradeLink");
    auto& toggle = rig.get("aiKnowledgeSongSwitch");
    ASSERT_TRUE(upgrade.isVisible());
    EXPECT_EQ(upgrade.getBounds().getCentreY(), toggle.getBounds().getCentreY()) << "the same row";
    EXPECT_LE(upgrade.getRight(), toggle.getX());
    EXPECT_TRUE(upgrade.getWantsKeyboardFocus());

    const auto walk = synth::test::walkTabOrder(*rig.chat);
    const auto at = [&](juce::Component& c) {
        return std::find(walk.forward.begin(), walk.forward.end(), &c) - walk.forward.begin();
    };
    EXPECT_LT(at(rig.chat->getTitleBar().knowledgeButton()), at(upgrade));
    EXPECT_LT(at(upgrade), at(toggle));
    EXPECT_LT(at(toggle), (long)walk.forward.size());
}

TEST_F(AIChatComponentTest, SignedInFreeKeepsUpgradeAndTheCardHoldsTheEmailAndSignOut) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig("free");
    EXPECT_TRUE(rig.get("aiUpgradeLink").isVisible());
    EXPECT_EQ(signInControls(*rig.chat), 0);
    const auto summary = synth::usageSummaryOf(rig.account.getSnapshot());
    bool signedOut = false;
    synth::UsageCard card(summary, [] {}, [&] { signedOut = true; });
    EXPECT_EQ(card.accountText(), "jane@example.com");
    ASSERT_NE(card.signOutButton(), nullptr);
    EXPECT_TRUE(card.signOutButton()->getWantsKeyboardFocus());
    EXPECT_EQ(card.signOutButton()->getTitle(), "Sign out");
    EXPECT_TRUE(card.getLocalBounds().contains(card.signOutButton()->getBounds()));
    card.signOutButton()->onClick();
    EXPECT_TRUE(signedOut);
}

TEST_F(AIChatComponentTest, ASignedInAccountWithNoKnownLimitStillHasTheCardToSignOutFrom) {
    synth::UsageSummary summary;
    summary.signedIn = true;
    synth::UsageCard card(summary, [] {}, [] {});
    EXPECT_NE(card.signOutButton(), nullptr);
    synth::UsageWidget widget;
    widget.setSummary(summary);
    EXPECT_TRUE(widget.isVisible());
}

TEST_F(AIChatComponentTest, AProPlanShowsNoUpgrade) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig("pro");
    EXPECT_FALSE(rig.get("aiUpgradeLink").isVisible());
}

TEST_F(AIChatComponentTest, HostedModeHasNoModelBoxAndSaysItInTheGreeting) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig hosted({}, true);
    auto& line = hosted.get("chatPrivacyLine");
    EXPECT_TRUE(line.isVisible());
    EXPECT_EQ(line.getParentComponent()->getComponentID(), "chatEmptyState");
    juce::ComboBox* picker = nullptr;
    for (auto* c : hosted.chat->getChildren())
        if (auto* box = dynamic_cast<juce::ComboBox*>(c))
            picker = box;
    ASSERT_NE(picker, nullptr);
    EXPECT_FALSE(picker->isVisible());

    PanelRig local({}, false);
    EXPECT_FALSE(local.get("chatPrivacyLine").isVisible());
    for (auto* c : local.chat->getChildren())
        if (auto* box = dynamic_cast<juce::ComboBox*>(c))
            EXPECT_TRUE(box->isVisible());
}

TEST_F(AIChatComponentTest, KnowledgeHasItsOwnGlyphThatDrawsInEveryTheme) {
    PanelRig rig;
    auto& button = rig.chat->getTitleBar().knowledgeButton();
    EXPECT_EQ(button.getGlyph(), synth::theme::Glyph::Knowledge) << "the pin means Pin help";
    for (const auto& theme : synth::theme::builtInThemes()) {
        juce::Image image(juce::Image::ARGB, 56, 56, true, juce::SoftwareImageType());
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        synth::theme::paintGlyph(g, button.getGlyph(), {0.0f, 0.0f, 28.0f, 28.0f}, theme.colors.textMuted);
        int painted = 0;
        for (int y = 0; y < 56; ++y)
            for (int x = 0; x < 56; ++x)
                painted += image.getPixelAt(x, y).getAlpha() > 0 ? 1 : 0;
        EXPECT_GT(painted, 60) << theme.id;
    }
}
