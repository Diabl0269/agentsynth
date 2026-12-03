// The AI pane's Studio glow and the finished song card: what the glow draws at each Depth level, that reduced motion
// stops every pulse, that every pending state has an animated indicator (bug kind static-state-no-progress), what the
// song card shows, the Play button's keyboard and mouse paths, and the look of the card in every theme.
#include "../../../TestWait.h"
#include "../../Layout/MainPopoverKeys.h"
#include "../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "../../Theme/ThemeSweep/ThemeSweepToolbarHelpers.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/BuildStepsCard.h"
#include "UI/Assistant/AIChatComponent/ChatEmptyState.h"
#include "UI/Assistant/AIChatComponent/SpinnerDot.h"
#include "UI/Assistant/AIChatComponent/StudioGlow.h"
#include "UI/Assistant/AIChatComponent/ThinkingDots.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TrackColour.h"

using namespace synth;
using synth::theme::DepthLevel;
namespace glow = synth::ui::studioglow;

namespace {

constexpr const char* kGlowPlan =
    R"({"plan":{"title":"Night Shift","genre":"Dark techno","bpm":174,"key":"A minor","special":"A rolling break.",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad"},
                {"name":"Drop","bars":32,"energy":5,"chords":"Am F","description":"break"},
                {"name":"Break","bars":16,"energy":2,"chords":"Am","description":"pad"}],
    "tracks":[{"name":"Drum kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Intro"]},
              {"name":"Reese bass","role":"bass","instrument":"Oscillator","sound":"y","sections":["Drop"]}],
    "lanes":[]},"price":{"units":5,"estimatedUsd":0.02},
    "steps":[{"id":"track:Drum kit","kind":"track","label":"Drum kit sound"},
             {"id":"sections","kind":"sections","label":"Laying out 3 sections"}],"token":"tok"})";

SongSession glowSession() {
    SongSession session;
    juce::String error;
    EXPECT_TRUE(songsteps::parsePlanReply(kGlowPlan, session.reply, error)) << error;
    session.adoptPlan(session.reply, true);
    session.requestText = "dark techno";
    return session;
}

void feedGlow(SongSession& session, const char* json) {
    const auto event = songsteps::parseStreamLine(json);
    ASSERT_TRUE(event.has_value()) << json;
    session.model.apply(*event);
}

void startGlowBuild(SongSession& session) {
    session.phase = SongSession::Phase::building;
    session.buildStartMs = juce::Time::getMillisecondCounter();
    feedGlow(session, R"({"type":"steps","steps":[{"id":"track:Drum kit","kind":"track","label":"Drum kit sound"},
        {"id":"sections","kind":"sections","label":"Laying out 3 sections"}]})");
    feedGlow(session, R"({"type":"step","id":"track:Drum kit","status":"running"})");
}

SongSession builtGlowSession() {
    auto session = glowSession();
    startGlowBuild(session);
    feedGlow(session, R"({"type":"done","envelope":{"mode":"merge"},"summary":{"sections":3,"seconds":200}})");
    session.phase = SongSession::Phase::built;
    return session;
}

synth::theme::Theme themeAt(const synth::theme::Theme& base, DepthLevel level) {
    auto theme = base;
    theme.treatment.depth = level;
    return theme;
}

// The card painted in `theme` (a card is built after the theme is in place, so it reads that theme at every paint).
struct CardInTheme {
    CardInTheme(const synth::theme::Theme& theme, SongSession& session)
        : env(theme, theme) {
        card = new BuildStepsCard(session, {});
        env.root.addAndMakeVisible(card);
        env.root.setSize(360, card->getRequiredHeight(360));
        card->setBounds(env.root.getLocalBounds());
    }
    juce::Image render() { return synth::test::theme_sweep::renderToImage(*card); }

    synth::test::theme_sweep::ThemedRoot env;
    BuildStepsCard* card = nullptr;
};

double imageDistance(const juce::Image& a, const juce::Image& b) {
    double sum = 0.0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x) {
            const auto p = a.getPixelAt(x, y);
            const auto q = b.getPixelAt(x, y);
            sum += std::abs((int)p.getRed() - (int)q.getRed()) + std::abs((int)p.getGreen() - (int)q.getGreen()) +
                   std::abs((int)p.getBlue() - (int)q.getBlue());
        }
    return sum;
}

void clickLikeAMouse(juce::Component& comp) {
    const auto pos = comp.getLocalBounds().getCentre().toFloat();
    auto event = [&] {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys(), 1.0f,
                                0.0f, 0.0f, 0.0f, 0.0f, &comp, &comp, juce::Time::getCurrentTime(), pos,
                                juce::Time::getCurrentTime(), 1, false);
    };
    comp.mouseDown(event());
    comp.mouseUp(event());
}

struct ReducedMotionGuard {
    explicit ReducedMotionGuard(bool reduced) { synth::ui::setReducedMotionForTest(reduced); }
    ~ReducedMotionGuard() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

} // namespace

TEST(StudioGlowStrength, ScalesWithTheDepthLevelAndEachThemesLoudness) {
    ReducedMotionGuard motion(false);
    const auto themes = synth::test::theme_sweep::sweepThemes();
    for (const auto& theme : themes) {
        EXPECT_FLOAT_EQ(glow::strength(themeAt(theme, DepthLevel::Flat)), 0.0f) << theme.id << ": Flat has no glow";
        EXPECT_GT(glow::strength(themeAt(theme, DepthLevel::Soft)), 0.0f) << theme.id;
        EXPECT_GT(glow::strength(themeAt(theme, DepthLevel::Rich)), glow::strength(themeAt(theme, DepthLevel::Soft)))
            << theme.id << ": Rich glows more than Soft";
    }
    float neon = 0.0f, loudestOther = 0.0f;
    for (const auto& theme : themes)
        (theme.id == "neon" ? neon : loudestOther) =
            juce::jmax(theme.id == "neon" ? neon : loudestOther, glow::strength(themeAt(theme, DepthLevel::Soft)));
    EXPECT_GT(neon, loudestOther) << "Neon is the loudest";
}

TEST(StudioGlowCard, RichGlowsAboveSoftButNotLoudInEveryTheme) {
    ReducedMotionGuard motion(false);
    auto session = builtGlowSession();
    double neon = 0.0, loudestOther = 0.0;
    for (const auto& base : synth::test::theme_sweep::sweepThemes()) {
        auto render = [&](DepthLevel level) {
            CardInTheme rig(themeAt(base, level), session);
            return rig.render();
        };
        const auto flat = render(DepthLevel::Flat);
        const double soft = imageDistance(render(DepthLevel::Soft), flat);
        const double rich = imageDistance(render(DepthLevel::Rich), flat);
        // Visibly stronger than Soft, yet never the wash over the card that a doubled boost drew.
        EXPECT_GE(rich, 1.4 * soft) << base.id << ": soft " << soft << ", rich " << rich;
        EXPECT_LE(rich, 2.2 * soft) << base.id << ": soft " << soft << ", rich " << rich;
        auto& slot = base.id == "neon" ? neon : loudestOther;
        slot = juce::jmax(slot, rich);
    }
    EXPECT_GT(neon, loudestOther) << "Neon is the loudest at Rich";
}

TEST(StudioGlowStrength, ReducedMotionTurnsTheGlowOff) {
    const auto theme = themeAt(synth::test::theme_sweep::sweepThemes().front(), DepthLevel::Rich);
    {
        ReducedMotionGuard motion(false);
        EXPECT_GT(glow::strength(theme), 0.0f);
    }
    ReducedMotionGuard motion(true);
    EXPECT_FLOAT_EQ(glow::strength(theme), 0.0f);
}

TEST(StudioGlowCard, TheCardPaintsMoreGlowAtEachLevelAndNoneAtFlat) {
    ReducedMotionGuard motion(false);
    const auto base = synth::test::theme_sweep::sweepThemes().front();
    auto session = builtGlowSession();
    auto render = [&](DepthLevel level) {
        CardInTheme rig(themeAt(base, level), session);
        return rig.render();
    };
    const auto flat = render(DepthLevel::Flat);
    const auto soft = render(DepthLevel::Soft);
    const auto rich = render(DepthLevel::Rich);
    ASSERT_EQ(flat.getWidth(), soft.getWidth());
    EXPECT_GT(imageDistance(soft, flat), 0.0) << "Soft draws the glow";
    EXPECT_GT(imageDistance(rich, flat), imageDistance(soft, flat)) << "Rich draws more of it";
    ReducedMotionGuard reduced(true);
    EXPECT_DOUBLE_EQ(imageDistance(render(DepthLevel::Rich), flat), 0.0)
        << "reduced motion draws the card exactly as Flat does";
}

TEST(StudioGlowCard, TheTitleLineUnderTheTitleBarFollowsTheLevelAndIsOffUnderReducedMotion) {
    ReducedMotionGuard motion(false);
    const auto base = synth::test::theme_sweep::sweepThemes().front();
    auto lineStrength = [&](DepthLevel level, bool reduced) {
        ReducedMotionGuard inner(reduced);
        synth::test::theme_sweep::ThemedRoot env(themeAt(base, level), themeAt(base, level));
        AudioEngine engine;
        synth::AIIntegrationService service(engine.getGraph());
        juce::ApplicationProperties props;
        juce::PropertiesFile::Options options;
        options.applicationName = "StudioGlowTest";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
        auto* chat = new synth::AIChatComponent(service, props);
        env.root.setSize(420, 600);
        env.root.addAndMakeVisible(chat);
        chat->setBounds(env.root.getLocalBounds());
        const auto image = synth::test::theme_sweep::renderToImage(*chat);
        const auto line = chat->titleLineBounds();
        const auto pixel = image.getPixelAt(line.getCentreX(), line.getY());
        const auto panel = image.getPixelAt(2, line.getY());
        return std::abs((int)pixel.getRed() - (int)panel.getRed()) +
               std::abs((int)pixel.getGreen() - (int)panel.getGreen()) +
               std::abs((int)pixel.getBlue() - (int)panel.getBlue());
    };
    EXPECT_EQ(lineStrength(DepthLevel::Flat, false), 0) << "Flat draws no line";
    EXPECT_GT(lineStrength(DepthLevel::Soft, false), 0);
    EXPECT_GE(lineStrength(DepthLevel::Rich, false), lineStrength(DepthLevel::Soft, false));
    EXPECT_EQ(lineStrength(DepthLevel::Rich, true), 0) << "reduced motion draws no line";
}

TEST(StudioGlowCard, AFinishedSongNamesItOnceAndShowsPlayPillsStripAndDots) {
    ReducedMotionGuard motion(false);
    auto session = builtGlowSession();
    BuildStepsCard card(session, {});
    card.setSize(360, card.getRequiredHeight(360));
    EXPECT_EQ(card.titleText(), "Night Shift");
    EXPECT_EQ(card.metaText(), juce::String("Dark techno") + juce::String::fromUTF8(" \xC2\xB7 ") + "1:28");
    int namings = 0;
    std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
        if (auto* label = dynamic_cast<juce::Label*>(&c))
            if (label->isShowing() || label->isVisible())
                if (label->getText().contains("Night Shift") || label->getText().contains("Built"))
                    ++namings;
        for (auto* child : c.getChildren())
            walk(*child);
    };
    walk(card);
    EXPECT_EQ(namings, 1) << "the name is in one visible label, and no label says Built";
    EXPECT_TRUE(card.playButtonForTesting().isVisible());
    EXPECT_EQ(card.summaryForTesting().pillTexts(), juce::StringArray({"174 BPM", "A minor", "2 tracks"}));
    const auto strengths = card.summaryForTesting().sectionStrengths();
    ASSERT_EQ(strengths.size(), 3u);
    EXPECT_FLOAT_EQ(strengths[0], 0.25f);
    EXPECT_FLOAT_EQ(strengths[1], 1.0f);
    EXPECT_GT(strengths[2], strengths[0]);
    EXPECT_LT(strengths[2], strengths[1]);
    const auto dots = card.summaryForTesting().trackDotColours();
    ASSERT_EQ(dots.size(), 2u);
    EXPECT_EQ(dots[0], synth::ui::trackPaletteColour(0));
    EXPECT_EQ(dots[1], synth::ui::trackPaletteColour(1));
    EXPECT_TRUE(card.nameLedShownForTesting()) << "the green LED sits before the name";
    EXPECT_LT(card.nameLedBoundsForTesting().getRight(), card.nameBoundsForTesting().getX());
    EXPECT_EQ(card.stepsFoldForTesting().isVisible(), true);
}

TEST(StudioGlowCard, TheLedAndPlayButtonAreOnlyOnAFinishedSong) {
    auto session = glowSession();
    startGlowBuild(session);
    BuildStepsCard card(session, {});
    card.setSize(360, card.getRequiredHeight(360));
    EXPECT_FALSE(card.nameLedShownForTesting());
    EXPECT_FALSE(card.playButtonForTesting().isVisible());
    EXPECT_FALSE(card.summaryForTesting().isVisible());
}

TEST(StudioGlowCard, PlayStartsTheSongFromTheStartByMouseAndByKeyboard) {
    auto session = builtGlowSession();
    int plays = 0;
    BuildStepsCard::Actions actions;
    actions.onPlay = [&] { ++plays; };
    BuildStepsCard card(session, std::move(actions));
    card.setSize(360, card.getRequiredHeight(360));
    auto& play = card.playButtonForTesting();
    clickLikeAMouse(play);
    EXPECT_EQ(plays, 1) << "a real press and release on the button plays";
    EXPECT_TRUE(play.keyPressed(main_popover::kSpace)) << "Space on the focused button is its own";
    synth::test::waitUntil([&] { return plays == 2; });
    EXPECT_EQ(plays, 2);
    EXPECT_FALSE(play.getTitle().isEmpty());
    EXPECT_FALSE(play.getTooltip().isEmpty());
}

// Bug kind static-state-no-progress: a request in flight and an updating plan are swept in AIPaneBusySweep
// (AIChatComponentWaitingTests.cpp); this adds the running build step, which both moves and breathes.
TEST(StudioGlowCard, AThemeSwitchRecoloursTheSongName) {
    auto session = builtGlowSession();
    const auto themes = synth::test::theme_sweep::sweepThemes();
    for (size_t i = 0; i < themes.size(); ++i) {
        const auto& before = themes[(i + 1) % themes.size()];
        CardInTheme shown(before, session);
        synth::theme::AppLookAndFeel after;
        after.applyTheme(themes[i]);
        shown.card->setLookAndFeel(&after);
        const auto& c = themes[i].colors;
        EXPECT_EQ(shown.card->titleColourForTesting(), glow::nameColour(c, c.surface)) << themes[i].id;
        shown.card->setLookAndFeel(nullptr);
    }
}

TEST(AIPaneStaticStateSweep, ARunningBuildStepHasAMovingIconAndABreathingRow) {
    ReducedMotionGuard motion(false);
    {
        auto session = glowSession();
        startGlowBuild(session);
        BuildStepsCard card(session, {});
        card.setSize(360, card.getRequiredHeight(360));
        EXPECT_EQ(card.nowIcon().getState(), ui::StepIconState::running) << "the step icon moves";
        EXPECT_TRUE(card.nowRowBreathingForTesting()) << "the running row breathes";
        EXPECT_TRUE(card.stepBox().breathingForTesting()) << "the running step block breathes";
    }
}

TEST(StudioGlowMotion, ReducedMotionStopsEveryPulseInThePane) {
    ReducedMotionGuard motion(true);
    juce::Component host;
    juce::VBlankAnimatorUpdater updater(&host);
    ThinkingDots dots;
    dots.startPulse(updater);
    EXPECT_FALSE(dots.isPulsing());
    for (int i = 0; i < ThinkingDots::kDots; ++i)
        EXPECT_FLOAT_EQ(dots.levelForTesting(i), 1.0f) << "the dots hold lit";
    SpinnerDot dot;
    dot.startPulse(updater);
    EXPECT_FALSE(dot.isPulsing());
    auto session = glowSession();
    startGlowBuild(session);
    BuildStepsCard card(session, {});
    card.setSize(360, card.getRequiredHeight(360));
    EXPECT_FALSE(card.nowRowBreathingForTesting());
    EXPECT_FALSE(card.stepBox().breathingForTesting());
}

TEST(StudioGlowMotion, TheThreeThinkingDotsPulseOneAfterAnother) {
    for (const float phase : {0.1f, 0.3f, 0.55f, 0.8f}) {
        const float a = ThinkingDots::levelAt(0, phase);
        const float b = ThinkingDots::levelAt(1, phase);
        const float c = ThinkingDots::levelAt(2, phase);
        EXPECT_FALSE(a == b && b == c) << "the dots are not in step at phase " << phase;
    }
    const float stagger = (float)(ThinkingDots::kStaggerMs / ThinkingDots::kCycleMs);
    for (const float phase : {0.2f, 0.45f})
        EXPECT_NEAR(ThinkingDots::levelAt(1, phase + stagger), ThinkingDots::levelAt(0, phase), 1e-4f)
            << "each dot is 1.2 s / 6 behind the one before";
    EXPECT_DOUBLE_EQ(ThinkingDots::kCycleMs, 1200.0);
    ReducedMotionGuard motion(false);
    juce::Component host;
    juce::VBlankAnimatorUpdater updater(&host);
    ThinkingDots dots;
    dots.startPulse(updater);
    ASSERT_TRUE(dots.isPulsing());
    dots.setPhaseForTesting(0.3f);
    EXPECT_NE(dots.levelForTesting(0), dots.levelForTesting(1));
    EXPECT_NE(dots.levelForTesting(1), dots.levelForTesting(2));
    dots.stopPulse(updater);
}

TEST(StudioGlowMotion, TheBreathingLoopIsOneAndAHalfSecondsAndStaysInRange) {
    ReducedMotionGuard motion(false);
    juce::Component host;
    juce::VBlankAnimatorUpdater updater(&host);
    glow::GlowPulse pulse;
    const auto theme = themeAt(synth::test::theme_sweep::sweepThemes().front(), DepthLevel::Soft);
    pulse.start(updater, theme, [] {});
    ASSERT_TRUE(pulse.isRunning());
    EXPECT_DOUBLE_EQ(glow::GlowPulse::kPeriodMs, 1600.0);
    float lo = 1.0f, hi = 0.0f;
    for (int i = 0; i <= 16; ++i) {
        pulse.setPhaseForTesting((float)i / 16.0f);
        lo = juce::jmin(lo, pulse.level());
        hi = juce::jmax(hi, pulse.level());
    }
    EXPECT_NEAR(lo, 0.55f, 1e-3f);
    EXPECT_NEAR(hi, 1.0f, 1e-3f);
    pulse.stop();
    glow::GlowPulse flat;
    flat.start(updater, themeAt(theme, DepthLevel::Flat), [] {});
    EXPECT_FALSE(flat.isRunning()) << "no glow at Flat, so nothing breathes";
}

TEST(ChatEmptyStateTest, ANewChatGreetsAndTheStartersFillTheInputWithoutSending) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "StudioGlowEmpty";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
    synth::AIChatComponent chat(service, props);
    chat.setSize(420, 700);
    ASSERT_NE(chat.getEmptyStateForTesting(), nullptr);
    EXPECT_TRUE(chat.emptyStateShownForTesting());
    auto* empty = dynamic_cast<ChatEmptyState*>(chat.getEmptyStateForTesting());
    ASSERT_NE(empty, nullptr);
    EXPECT_EQ(empty->greetingText(), "Hey, I'm Synthy");
    EXPECT_EQ(empty->mascotBoundsForTesting().getWidth(), ChatEmptyState::kMascotSize);
    for (int i = 0; i < ChatEmptyState::kStarters; ++i) {
        EXPECT_FALSE(empty->starterForTesting(i).getButtonText().isEmpty());
        EXPECT_FALSE(empty->starterForTesting(i).getTooltip().isEmpty());
    }
    for (int i = 0; i < ChatEmptyState::kStarters; ++i)
        EXPECT_FALSE(static_cast<juce::Component&>(empty->starterForTesting(i)).keyPressed(main_popover::kSpace))
            << "Space stays the transport";
    EXPECT_EQ(chat.getInputFieldForTesting().getText(), juce::String());
    chat.pressStarterForTesting(0);
    EXPECT_EQ(chat.getInputFieldForTesting().getText(), empty->starterForTesting(0).getButtonText());
    EXPECT_EQ(chat.getMessageCountForTesting(), 0u) << "a starter only fills the box";
}

// The greeting is transparent and sits over the message list, so a bubble painted while it is still on screen draws its
// border through the words. In no frame may both show.
TEST(ChatEmptyStateTest, NoMessageShowsUnderTheGreetingWhileItLeaves) {
    ReducedMotionGuard motion(false);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    {
        AudioEngine engine;
        synth::AIIntegrationService service(engine.getGraph());
        juce::ApplicationProperties props;
        juce::PropertiesFile::Options options;
        options.applicationName = "StudioGlowHandOff";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
        synth::AIChatComponent chat(service, props);
        chat.setSize(420, 700);
        auto* empty = chat.getEmptyStateForTesting();
        juce::Viewport* list = nullptr;
        for (auto* child : chat.getChildren())
            if (auto* v = dynamic_cast<juce::Viewport*>(child))
                list = v;
        ASSERT_NE(list, nullptr);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);

        chat.setThinkingForTesting(true); // the same redraw a sent message takes
        for (float t : {0.0f, 0.5f, 0.9f}) {
            synth::ui::FadeVisibility::stepAllForTest(t);
            ASSERT_TRUE(empty->isVisible()) << "the greeting fades, it does not pop";
            EXPECT_FALSE(list->isVisible()) << "a message under the greeting at " << t;
        }
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        EXPECT_FALSE(empty->isVisible());
        EXPECT_TRUE(list->isVisible()) << "the list takes the greeting's place";
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        EXPECT_FLOAT_EQ(list->getAlpha(), 1.0f);
        chat.setThinkingForTesting(false);
    }
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(ChatEmptyStateTest, TheHaloGrowsWithTheDepthLevelAndIsOffAtFlatAndUnderReducedMotion) {
    ReducedMotionGuard motion(false);
    const auto base = synth::test::theme_sweep::sweepThemes().front();
    auto render = [&](DepthLevel level) {
        synth::test::theme_sweep::ThemedRoot env(themeAt(base, level), themeAt(base, level));
        ChatEmptyState greeting;
        env.root.addAndMakeVisible(greeting);
        env.root.setSize(360, 500);
        greeting.setBounds(env.root.getLocalBounds());
        return synth::test::theme_sweep::renderToImage(greeting);
    };
    const auto flat = render(DepthLevel::Flat);
    const auto soft = render(DepthLevel::Soft);
    const auto rich = render(DepthLevel::Rich);
    EXPECT_GT(imageDistance(soft, flat), 0.0) << "Soft draws the halo";
    EXPECT_GT(imageDistance(rich, flat), imageDistance(soft, flat)) << "Rich draws more of it";
    ReducedMotionGuard reduced(true);
    EXPECT_DOUBLE_EQ(imageDistance(render(DepthLevel::Rich), flat), 0.0) << "no halo under reduced motion";
}

TEST(ChatEmptyStateTest, TheGreetingRisesAsItFadesInAndNotUnderReducedMotion) {
    synth::ui::ShownFade::setAnimateOffScreenForTest(true);
    {
        ReducedMotionGuard motion(false);
        ChatEmptyState greeting;
        greeting.setSize(360, 500);
        greeting.playEntrance();
        EXPECT_FLOAT_EQ(greeting.entranceForTesting(), 0.0f);
        EXPECT_FLOAT_EQ(greeting.getTransform().getTranslationY(), ChatEmptyState::kEntranceRise);
        greeting.stepEntranceForTesting(ChatEmptyState::kEntranceMs / 2.0);
        EXPECT_GT(greeting.entranceForTesting(), 0.0f);
        EXPECT_LT(greeting.entranceForTesting(), 1.0f);
        greeting.stopEntrance();
        EXPECT_FLOAT_EQ(greeting.entranceForTesting(), 1.0f);
        EXPECT_FLOAT_EQ(greeting.getTransform().getTranslationY(), 0.0f);
    }
    {
        ReducedMotionGuard motion(true);
        ChatEmptyState greeting;
        greeting.playEntrance();
        EXPECT_FLOAT_EQ(greeting.entranceForTesting(), 1.0f) << "no entrance under reduced motion";
        EXPECT_FLOAT_EQ(greeting.getTransform().getTranslationY(), 0.0f);
    }
    synth::ui::ShownFade::setAnimateOffScreenForTest(false);
}

TEST(ChatEmptyStateTest, DownFromTheEmptyMessageBoxReachesTheThreeStartersInTurn) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "StudioGlowStarterKeys";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
    synth::AIChatComponent chat(service, props);
    chat.setSize(420, 700);
    auto* empty = dynamic_cast<ChatEmptyState*>(chat.getEmptyStateForTesting());
    ASSERT_NE(empty, nullptr);
    auto& input = chat.getInputFieldForTesting();
    auto* first = &empty->starterForTesting(0);
    auto* second = &empty->starterForTesting(1);
    auto* third = &empty->starterForTesting(2);
    EXPECT_EQ(synth::ui::neighbourStop(chat, &input, +1), first) << "Down from the box is the first starter";
    EXPECT_EQ(synth::ui::neighbourStop(chat, first, +1), second);
    EXPECT_EQ(synth::ui::neighbourStop(chat, second, +1), third);
    EXPECT_EQ(synth::ui::neighbourStop(chat, first, -1), &input) << "Up goes back to the box";
    auto* afterStarters = synth::ui::neighbourStop(chat, third, +1);
    ASSERT_NE(afterStarters, nullptr);
    EXPECT_EQ(afterStarters->getComponentID(), "aiSendButton") << "Send stays reachable by arrows";
}

// A theme switch must reach text that was typed before it: dark theme's white on a light box reads as an empty box.
TEST(ChatEmptyStateTest, TypedTextStaysReadableAfterAThemeSwitch) {
    const auto themes = synth::test::theme_sweep::sweepThemes();
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "StudioGlowTypedText";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
    for (size_t i = 0; i < themes.size(); ++i) {
        synth::theme::AppLookAndFeel before, after;
        before.applyTheme(themes[(i + 1) % themes.size()]);
        after.applyTheme(themes[i]);
        synth::AIChatComponent chat(service, props);
        chat.setLookAndFeel(&before);
        chat.setSize(420, 700);
        auto& input = chat.getInputFieldForTesting();
        input.setText("MMMMMMMM", false);
        chat.setLookAndFeel(&after);
        const auto image = input.createComponentSnapshot(input.getLocalBounds());
        const auto wanted = after.findColour(juce::TextEditor::textColourId);
        int matching = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x) {
                const auto px = image.getPixelAt(x, y);
                if (std::abs((int)px.getRed() - (int)wanted.getRed()) < 24 &&
                    std::abs((int)px.getGreen() - (int)wanted.getGreen()) < 24 &&
                    std::abs((int)px.getBlue() - (int)wanted.getBlue()) < 24)
                    ++matching;
            }
        EXPECT_GT(matching, 20) << themes[i].id << ": the typed text is drawn in the new theme's text colour";
        chat.setLookAndFeel(nullptr);
    }
}

TEST_F(AIChatComponentTest, TheSongCardLooksRightInEveryTheme) {
    using namespace synth::test::theme_sweep;
    ReducedMotionGuard motion(false);
    const auto themes = sweepThemes();
    for (size_t i = 0; i < themes.size(); ++i) {
        auto session = builtGlowSession();
        CardInTheme rig(themes[i], session);
        const auto image = rig.render();
        writeSweepPng("ai-song-card", themes[i].id, image);
        const auto& colours = themes[i].colors;
        const auto name = glow::nameColour(colours, colours.surface);
        EXPECT_GE(contrastRatio(name, colours.surface), 3.0) << themes[i].id << ": the song name reads on the card";
        EXPECT_GE(contrastRatio(colours.textMuted, colours.surface), 3.0) << themes[i].id << ": genre and length";
        EXPECT_GE(contrastRatio(colours.success, colours.surface), 2.0) << themes[i].id << ": the green LED";
        const auto led = rig.card->nameLedBoundsForTesting();
        EXPECT_FALSE(led.isEmpty()) << themes[i].id;
        const auto ledPixel = image.getPixelAt(led.getCentreX(), led.getCentreY());
        EXPECT_GT(std::abs((int)ledPixel.getGreen() - (int)colours.surface.getGreen()) +
                      std::abs((int)ledPixel.getRed() - (int)colours.surface.getRed()),
                  20)
            << themes[i].id << ": the LED is drawn";
    }
}
