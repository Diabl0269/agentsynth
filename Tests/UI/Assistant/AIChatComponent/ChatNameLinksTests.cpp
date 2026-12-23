// ChatNameLinksTests.cpp
// Names of parts in Synthy's replies are links (docs/ai/chat-component.md#names-in-replies): which runs of a text link
// (find), the mouse path on the message's text (hover lights, a click selects, Cmd adds, a double click shows and never
// replies to words, a drag from a link still selects text), the keys, a plan row's part, and the app side that
// names, lights, selects and shows the parts of a real canvas and timeline.

#include "../../../TestWait.h"
#include "../../Graph/GraphEditor/GraphEditorTestHelpers.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentNameLinks.h"
#include "MainComponent/MainComponentPoint.h"
#include "PlanRig.h"
#include "Project/ViewDoc.h"
#include "TestMode/TestModeStateProvider.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"
#include "UI/Assistant/AIChatComponent/PlanRowView.h"
#include "UI/Assistant/AIChatComponent/SelectableChatText.h"
#include "UI/Assistant/PartLitWash.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

namespace {

namespace nl = synth::namelinks;
using nl::PartKind;
using nl::PartRef;

PartRef card(const juce::String& name, const juce::String& id = "1") { return {PartKind::card, id, name}; }
PartRef track(const juce::String& name, const juce::String& id = "1") { return {PartKind::track, id, name}; }
PartRef clip(const juce::String& name, const juce::String& id = "1") { return {PartKind::clip, id, name}; }

juce::StringArray linkTexts(const juce::String& text, const std::vector<PartRef>& parts) {
    juce::StringArray out;
    for (const auto& link : nl::find(text, parts))
        out.add(text.substring(link.range.getStart(), link.range.getEnd()));
    return out;
}

// Installs fake hooks over a fixed list of parts and records every call, for one test.
struct FakeHooks {
    struct Call {
        juce::String what;
        PartRef part;
        bool flag = false;
    };

    explicit FakeHooks(std::vector<PartRef> list)
        : parts(std::move(list)) {
        nl::Hooks h;
        h.parts = [this] { return parts; };
        h.light = [this](const PartRef& p, bool on) { calls.push_back({"light", p, on}); };
        h.select = [this](const PartRef& p, bool additive) { calls.push_back({"select", p, additive}); };
        h.reveal = [this](const PartRef& p) { calls.push_back({"reveal", p, false}); };
        nl::setHooks(std::move(h));
    }
    ~FakeHooks() {
        nl::setHooks({});
        nl::probe() = {};
    }
    FakeHooks(const FakeHooks&) = delete;
    FakeHooks& operator=(const FakeHooks&) = delete;

    int count(const juce::String& what) const {
        int n = 0;
        for (const auto& c : calls)
            n += c.what == what ? 1 : 0;
        return n;
    }
    const Call* last(const juce::String& what) const {
        for (auto it = calls.rbegin(); it != calls.rend(); ++it)
            if (it->what == what)
                return &*it;
        return nullptr;
    }

    std::vector<PartRef> parts;
    std::vector<Call> calls;
};

constexpr const char* kText = "Turn up the Reverb, then sweep the Filter 2 slowly.";

// One assistant message's text, in a parent, with links on, and real mouse events sent to it.
struct TextRig {
    explicit TextRig(const juce::String& message = kText) {
        parent.setSize(420, 120);
        parent.addAndMakeVisible(text);
        text.setBounds(0, 0, 400, 100);
        text.setMessage(message, juce::Font(juce::FontOptions(14.0f)), juce::Colours::white);
        text.enableNameLinks();
        text.onReplyToWords = [this](juce::Range<int>) { ++replies; };
    }

    juce::Point<int> centreOf(const juce::String& words) {
        const int at = text.getText().indexOf(words);
        return text.getTextBounds({at, at + words.length()}).getBounds().getCentre();
    }

    juce::MouseEvent event(juce::Point<int> at, juce::ModifierKeys mods, int clicks, bool dragged,
                           juce::Point<int> downAt) {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(),
                                mods.withFlags(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &text, &text, now, downAt.toFloat(), now, clicks, dragged);
    }
    void press(juce::Point<int> at, juce::ModifierKeys mods = {}, int clicks = 1) {
        text.mouseDown(event(at, mods, clicks, false, at));
    }
    void release(juce::Point<int> at, juce::ModifierKeys mods = {}, int clicks = 1) {
        text.mouseUp(event(at, mods, clicks, false, at));
        synth::test::flushMessageQueue();
    }
    void click(const juce::String& words, juce::ModifierKeys mods = {}, int clicks = 1) {
        const auto at = centreOf(words);
        press(at, mods, clicks);
        release(at, mods, clicks);
    }
    void moveTo(juce::Point<int> at) { text.mouseMove(event(at, juce::ModifierKeys(), 1, false, at)); }
    bool key(int code, juce::ModifierKeys mods = {}) {
        const bool taken = text.keyPressed(juce::KeyPress(code, mods, 0));
        synth::test::flushMessageQueue();
        return taken;
    }

    juce::Component parent;
    synth::SelectableChatText text;
    int replies = 0;
};

const std::vector<PartRef> kParts{card("Reverb", "10"), card("Filter 2", "11"), track("Keys", "1"), clip("Intro", "5")};

} // namespace

// ---- find ----------------------------------------------------------------------------------------------------------

TEST(NameLinksFind, ARunThatIsExactlyAPartsNameLinks) {
    EXPECT_EQ(linkTexts(kText, kParts), juce::StringArray({"Reverb", "Filter 2"}));
    const auto links = nl::find("Add Reverb.", kParts);
    ASSERT_EQ(links.size(), 1u);
    EXPECT_EQ(links[0].range, juce::Range<int>(4, 10));
    EXPECT_EQ(links[0].part, card("Reverb", "10"));
}

TEST(NameLinksFind, WholeWordsOnlyAndCaseSensitive) {
    const std::vector<PartRef> parts{card("Filter", "1")};
    EXPECT_TRUE(linkTexts("a filter sweep", parts).isEmpty()) << "case matters";
    EXPECT_TRUE(linkTexts("the Filters hum", parts).isEmpty()) << "a letter right after";
    EXPECT_TRUE(linkTexts("Filter2 is odd", parts).isEmpty()) << "a digit right after";
    EXPECT_TRUE(linkTexts("preFilter", parts).isEmpty()) << "a letter right before";
    EXPECT_EQ(linkTexts("(Filter), Filter.", parts).size(), 2) << "punctuation is a boundary";
}

TEST(NameLinksFind, TheLongestNameWinsAndLinksNeverOverlap) {
    const std::vector<PartRef> parts{card("Bass", "1"), card("Bass 1", "2")};
    const auto links = nl::find("Raise Bass 1 and Bass.", parts);
    ASSERT_EQ(links.size(), 2u);
    EXPECT_EQ(links[0].part.id, "2") << "\"Bass 1\" is one link, not \"Bass\" and a stray 1";
    EXPECT_EQ(links[1].part.id, "1");
    EXPECT_EQ(links[0].range, juce::Range<int>(6, 12));
}

TEST(NameLinksFind, ACardBeatsATrackAndATrackBeatsAClip) {
    EXPECT_EQ(nl::find("Bass", {clip("Bass", "3"), track("Bass", "2"), card("Bass", "1")}).front().part.kind,
              PartKind::card);
    EXPECT_EQ(nl::find("Bass", {clip("Bass", "3"), track("Bass", "2")}).front().part.kind, PartKind::track);
    EXPECT_EQ(nl::find("Bass", {clip("Bass", "3")}).front().part.kind, PartKind::clip);
}

TEST(NameLinksFind, TwoDifferentPartsOfOneKindWithOneNameLinkNothing) {
    EXPECT_TRUE(nl::find("Clip 1", {clip("Clip 1", "1"), clip("Clip 1", "2")}).empty());
    EXPECT_TRUE(nl::find("Clip 1", {clip("Clip 1", "1"), clip("Clip 1", "2"), track("Other", "1")}).empty());
    EXPECT_EQ(nl::find("Clip 1", {clip("Clip 1", "1"), clip("Clip 1", "1")}).size(), 1u) << "one part listed twice";
    EXPECT_EQ(nl::find("Clip 1", {clip("Clip 1", "1"), clip("Clip 1", "2"), card("Clip 1", "9")}).size(), 1u)
        << "the card still links: the clips do not compete with it";
}

TEST(NameLinksFind, ANameUnderTwoCharactersLinksNothing) {
    EXPECT_TRUE(nl::find("A and B", {card("A", "1"), card("", "2")}).empty());
    EXPECT_EQ(nl::find("Go to AB", {card("AB", "1")}).size(), 1u);
}

TEST(NameLinksFind, NoHooksLinkNothing) {
    nl::setHooks({});
    EXPECT_TRUE(nl::linksIn(kText).empty());
}

// ---- the text view's mouse ------------------------------------------------------------------------------------------

TEST(NameLinksText, ACleanTextHasItsLinksAndTheProbeNamesThem) {
    FakeHooks hooks(kParts);
    TextRig rig;
    ASSERT_EQ(rig.text.nameLinks().links().size(), 2u);
    EXPECT_EQ(nl::probe().links, "Reverb | Filter 2");
}

TEST(NameLinksText, AClickOnALinkSelectsThePartAndAddsNothing) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.click("Reverb");
    ASSERT_EQ(hooks.count("select"), 1);
    EXPECT_EQ(hooks.last("select")->part, card("Reverb", "10"));
    EXPECT_FALSE(hooks.last("select")->flag);
    EXPECT_EQ(hooks.count("reveal"), 0);
    EXPECT_TRUE(rig.text.getHighlightedRegion().isEmpty()) << "a press on a link selects no text";
}

TEST(NameLinksText, ACommandClickAddsThePart) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.click("Filter 2", juce::ModifierKeys(juce::ModifierKeys::commandModifier));
    ASSERT_EQ(hooks.count("select"), 1);
    EXPECT_TRUE(hooks.last("select")->flag);
    EXPECT_EQ(hooks.last("select")->part.id, "11");
}

TEST(NameLinksText, ADoubleClickShowsThePartAndNeverRepliesToWords) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.click("Reverb");
    const auto at = rig.centreOf("Reverb");
    rig.press(at, {}, 2);
    rig.text.mouseDoubleClick(rig.event(at, {}, 2, false, at));
    rig.release(at, {}, 2);
    EXPECT_EQ(hooks.count("reveal"), 1);
    EXPECT_TRUE(rig.text.getHighlightedRegion().isEmpty());
    EXPECT_EQ(hooks.last("reveal")->part.id, "10");
    EXPECT_EQ(rig.replies, 0) << "the word under a double click is not a reply";
}

TEST(NameLinksText, ADoubleClickOnPlainWordsStillRepliesToThem) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.press(rig.centreOf("sweep"), {}, 2);
    rig.text.mouseDoubleClick(rig.event(rig.centreOf("sweep"), {}, 2, false, rig.centreOf("sweep")));
    rig.release(rig.centreOf("sweep"), {}, 2);
    EXPECT_EQ(rig.replies, 1) << "only a link is spared";
    EXPECT_EQ(hooks.count("select"), 0);
}

TEST(NameLinksText, HoverLightsALinkAndLeavingUnlightsIt) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.moveTo(rig.centreOf("Reverb"));
    ASSERT_NE(hooks.last("light"), nullptr);
    EXPECT_TRUE(hooks.last("light")->flag);
    EXPECT_EQ(hooks.last("light")->part.id, "10");
    EXPECT_EQ(rig.text.getMouseCursor(), juce::MouseCursor(juce::MouseCursor::PointingHandCursor));

    rig.moveTo(rig.centreOf("Turn"));
    EXPECT_FALSE(hooks.last("light")->flag);
    EXPECT_EQ(hooks.count("light"), 2);

    rig.moveTo(rig.centreOf("Filter 2"));
    EXPECT_EQ(hooks.last("light")->part.id, "11");
    rig.text.mouseExit(rig.event(rig.centreOf("Filter 2"), {}, 1, false, rig.centreOf("Filter 2")));
    EXPECT_FALSE(hooks.last("light")->flag) << "the pointer leaving the message lets the part go";
}

TEST(NameLinksText, TheTipOverALinkSaysWhatItDoes) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.text.setTooltip("Drag to select, Cmd+C to copy");
    rig.moveTo(rig.centreOf("Reverb"));
    EXPECT_EQ(rig.text.getTooltip(), "Click selects Reverb, double-click shows it, Cmd-click adds it");
    rig.moveTo(rig.centreOf("Turn"));
    EXPECT_EQ(rig.text.getTooltip(), "Drag to select, Cmd+C to copy");
}

TEST(NameLinksText, ADragThatStartsOnALinkStillSelectsText) {
    FakeHooks hooks(kParts);
    TextRig rig;
    const auto box = rig.text.getTextBounds({rig.text.getText().indexOf("Reverb"), rig.text.getText().length()});
    const auto from = rig.centreOf("Reverb");
    const auto to = juce::Point<int>(box.getBounds().getRight() - 2, from.y);
    rig.text.mouseDown(rig.event(from, {}, 1, false, from));
    rig.text.mouseDrag(rig.event(to, {}, 1, true, from));
    rig.text.mouseUp(rig.event(to, {}, 1, true, from));
    synth::test::flushMessageQueue();
    EXPECT_FALSE(rig.text.getHighlightedRegion().isEmpty());
    EXPECT_EQ(rig.replies, 1) << "a drag ending on a selection replies to it, as it always did";
    EXPECT_EQ(hooks.count("select"), 0) << "and is no click on the link";
}

TEST(NameLinksText, ARightClickOnALinkIsTheTextMenusNotALink) {
    FakeHooks hooks(kParts);
    TextRig rig;
    const auto at = rig.centreOf("Reverb");
    const juce::ModifierKeys right(juce::ModifierKeys::rightButtonModifier);
    EXPECT_EQ(rig.text.nameLinks().linkAt(at), 0);
    rig.text.mouseUp(rig.event(at, right, 1, false, at));
    synth::test::flushMessageQueue();
    EXPECT_EQ(hooks.count("select"), 0);
}

// ---- the keys -------------------------------------------------------------------------------------------------------

TEST(NameLinksKeys, RightStepsThroughTheLinksAndStopsAtTheEnd) {
    FakeHooks hooks(kParts);
    TextRig rig;
    EXPECT_TRUE(rig.key(juce::KeyPress::rightKey));
    EXPECT_EQ(nl::probe().focused, "Reverb");
    EXPECT_TRUE(hooks.last("light")->flag);
    EXPECT_EQ(hooks.last("light")->part.name, "Reverb");
    EXPECT_TRUE(rig.key(juce::KeyPress::rightKey));
    EXPECT_EQ(nl::probe().focused, "Filter 2");
    EXPECT_TRUE(rig.key(juce::KeyPress::rightKey));
    EXPECT_EQ(nl::probe().focused, "Filter 2") << "the last link holds";
    EXPECT_TRUE(rig.key(juce::KeyPress::leftKey));
    EXPECT_EQ(nl::probe().focused, "Reverb");
}

TEST(NameLinksKeys, ReturnSelectsCommandReturnAddsOptionReturnShows) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.key(juce::KeyPress::rightKey);
    rig.key(juce::KeyPress::returnKey);
    ASSERT_EQ(hooks.count("select"), 1);
    EXPECT_FALSE(hooks.last("select")->flag);
    EXPECT_EQ(hooks.last("select")->part.name, "Reverb");

    rig.key(juce::KeyPress::returnKey, juce::ModifierKeys(juce::ModifierKeys::commandModifier));
    ASSERT_EQ(hooks.count("select"), 2);
    EXPECT_TRUE(hooks.last("select")->flag);

    rig.key(juce::KeyPress::returnKey, juce::ModifierKeys(juce::ModifierKeys::altModifier));
    EXPECT_EQ(hooks.count("reveal"), 1);
    EXPECT_EQ(rig.replies, 0);
}

TEST(NameLinksKeys, EscapeAndLosingTheKeysLetTheLinkGo) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.key(juce::KeyPress::rightKey);
    EXPECT_TRUE(rig.key(juce::KeyPress::escapeKey));
    EXPECT_TRUE(nl::probe().focused.isEmpty());
    EXPECT_FALSE(hooks.last("light")->flag);

    rig.key(juce::KeyPress::rightKey);
    const int lights = hooks.count("light");
    rig.text.focusLost(juce::Component::focusChangedDirectly);
    EXPECT_GT(hooks.count("light"), lights);
    EXPECT_FALSE(hooks.last("light")->flag);
    EXPECT_TRUE(nl::probe().focused.isEmpty());
}

TEST(NameLinksKeys, ReturnWithWordsHighlightedStillRepliesToThem) {
    FakeHooks hooks(kParts);
    TextRig rig;
    rig.key(juce::KeyPress::rightKey);
    rig.text.setHighlightedRegion({0, 4});
    rig.key(juce::KeyPress::returnKey);
    EXPECT_EQ(rig.replies, 1);
    EXPECT_EQ(hooks.count("select"), 0);
}

TEST(NameLinksKeys, WithNoLinksTheArrowsBehaveAsTheyAlwaysDid) {
    FakeHooks hooks(std::vector<PartRef>{}); // hooks, but nothing to link
    TextRig linked("Turn up the Reverb, then sweep.");
    synth::SelectableChatText plain;
    plain.setBounds(0, 0, 400, 100);
    plain.setMessage("Turn up the Reverb, then sweep.", juce::Font(juce::FontOptions(14.0f)), juce::Colours::white);
    const juce::KeyPress right(juce::KeyPress::rightKey);
    EXPECT_EQ(linked.text.keyPressed(right), plain.keyPressed(right));
    EXPECT_EQ(linked.text.getCaretPosition(), plain.getCaretPosition());
    EXPECT_TRUE(nl::probe().focused.isEmpty());
}

// ---- a plan row's part ----------------------------------------------------------------------------------------------

TEST(NameLinksPlanRow, ThePartNameIsALinkAndTheRestOfTheRowIsClickThrough) {
    FakeHooks hooks(kParts);
    synth::PlanChangeRow row;
    row.part = "Reverb";
    row.setting = "Mix";
    row.before = "20%";
    row.after = "60%";
    synth::PlanRowView view(row, 0);
    view.setSize(420, synth::PlanRowView::kHeight);
    EXPECT_TRUE(view.hitTest(6, 10)) << "the part's name takes the mouse";
    EXPECT_FALSE(view.hitTest(300, 10)) << "the values stay click-through";

    const auto at = juce::Point<float>(6.0f, 10.0f);
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    auto send = [&](int clicks, juce::ModifierKeys mods) {
        juce::MouseEvent e(source, at, mods.withFlags(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                           0.0f, &view, &view, now, at, now, clicks, false);
        view.mouseMove(e);
        view.mouseUp(e);
        synth::test::flushMessageQueue();
    };
    send(1, {});
    send(1, juce::ModifierKeys(juce::ModifierKeys::commandModifier));
    send(2, {});
    EXPECT_EQ(hooks.count("select"), 2);
    EXPECT_TRUE(hooks.calls[hooks.calls.size() - 1].what == "reveal");
    EXPECT_EQ(hooks.count("reveal"), 1);
    EXPECT_TRUE(hooks.count("light") >= 1);
}

// Regression test for FRO2692: only the row's part name lit the part, the setting and values of the row did nothing.
TEST(NameLinksPlanRow, ThePointerAnywhereOnTheRowLightsThePartWhileTheRowStaysClickThrough) {
    FakeHooks hooks(kParts);
    synth::PlanChangeRow row;
    row.part = "Reverb";
    row.setting = "Mix";
    row.before = "20%";
    row.after = "60%";
    juce::Component parent;
    parent.setSize(420, 80);
    parent.setVisible(true);
    synth::PlanRowView view(row, 0);
    parent.addAndMakeVisible(view);
    view.setBounds(0, 10, 420, synth::PlanRowView::kHeight);
    juce::Component outside;
    parent.addAndMakeVisible(outside);
    outside.setBounds(0, 50, 420, 20);

    // The pointer is over whatever the parent finds there; the row's listener on the parent hears every move. Events
    // go to that listener as the parent's nested-listener dispatch sends them, so no native window is needed.
    auto move = [&](juce::Point<int> at) {
        auto* under = parent.getComponentAt(at);
        ASSERT_NE(under, nullptr);
        const auto local = under->getLocalPoint(&parent, at);
        view.rowHoverListener().mouseMove(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                                                           local.toFloat(), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f,
                                                           0.0f, 0.0f, under, under, juce::Time::getCurrentTime(),
                                                           local.toFloat(), juce::Time::getCurrentTime(), 0, false));
        synth::test::flushMessageQueue();
    };
    EXPECT_FALSE(view.hitTest(300, 10)) << "the values stay click-through";
    EXPECT_NE(parent.getComponentAt(juce::Point<int>(300, 20)), &view)
        << "the parent, not the row, is under the pointer there";
    move({300, 20});
    ASSERT_NE(hooks.last("light"), nullptr);
    EXPECT_TRUE(hooks.last("light")->flag) << "the pointer on the values lights the Reverb";
    EXPECT_EQ(hooks.last("light")->part.name, "Reverb");
    move({300, 60});
    EXPECT_FALSE(hooks.last("light")->flag) << "below the row it goes out";
}

TEST(NameLinksPlanRow, APartThatIsNoPartOfTheProjectIsNoLink) {
    FakeHooks hooks(kParts);
    synth::PlanChangeRow row;
    row.part = "Cable";
    row.setting = "Delay to Reverb";
    row.after = "added";
    synth::PlanRowView view(row, 0);
    view.setSize(420, synth::PlanRowView::kHeight);
    EXPECT_FALSE(view.hitTest(6, 10));
}

// ---- the app side ---------------------------------------------------------------------------------------------------

namespace {

struct AppRig {
    AudioEngine engine;
    juce::Component host;
    GraphEditor editor{engine};
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    synth::TrackId keys;
    synth::ClipId intro, verse;
    int canvasShown = 0, timelineShown = 0;
    std::unique_ptr<MainComponentNameLinks> links;

    AppRig() {
        host.setSize(1600, 800);
        host.addAndMakeVisible(editor);
        host.addAndMakeVisible(panel);
        editor.setBounds(0, 0, 1000, 700);
        panel.setBounds(1000, 0, 600, 500);
        panel.setTimelineDoc(&doc);
        keys = doc.addTrack(synth::TrackKind::Midi, "Keys");
        intro = doc.addClip(keys, 0.0, 4.0, "Intro");
        verse = doc.addClip(keys, 8.0, 4.0, "Verse");
        links = wireNameLinks(editor, panel, doc, host, {[this] { ++canvasShown; }, [this] { ++timelineShown; }});
    }
    ~AppRig() { links.reset(); }

    PartRef cardNamed(const juce::String& name) {
        for (const auto& part : links->parts())
            if (part.kind == PartKind::card && part.name == name)
                return part;
        ADD_FAILURE() << "no card " << name;
        return {};
    }
    ModuleComponent* moduleOf(const PartRef& part) {
        for (auto* m : editor.getModuleComponents())
            if (m->getNodeId().uid == (juce::uint32)part.id.getIntValue())
                return m;
        return nullptr;
    }
    std::vector<juce::String> names(PartKind kind) {
        std::vector<juce::String> out;
        for (const auto& part : links->parts())
            if (part.kind == kind)
                out.push_back(part.name);
        return out;
    }
};

} // namespace

TEST(NameLinksApp, PartsAreEveryCardNumberedLikeTheChipsAndEveryTrackAndClip) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Oscillator", {100, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Oscillator", {500, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Delay", {900, 100}, nullptr);
    const auto cards = rig.names(PartKind::card);
    EXPECT_NE(std::find(cards.begin(), cards.end(), juce::String("Oscillator 1")), cards.end());
    EXPECT_NE(std::find(cards.begin(), cards.end(), juce::String("Oscillator 2")), cards.end());
    EXPECT_NE(std::find(cards.begin(), cards.end(), juce::String("Delay")), cards.end());
    EXPECT_EQ(std::find(cards.begin(), cards.end(), juce::String("Oscillator")), cards.end())
        << "two cards that read alike are never both called by the bare title";
    EXPECT_EQ(rig.names(PartKind::track), std::vector<juce::String>{"Keys"});
    EXPECT_EQ(rig.names(PartKind::clip), (std::vector<juce::String>{"Intro", "Verse"}));
}

TEST(NameLinksApp, SelectingACardOnScreenSelectsItAndLeavesTheViewAlone) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    const auto part = rig.cardNamed("Delay");
    const auto before = rig.editor.getVisibleCanvasRect();
    rig.links->select(part, false);
    EXPECT_EQ(rig.editor.getSelectionCount(), 1);
    EXPECT_TRUE(rig.editor.isNodeSelected(juce::AudioProcessorGraph::NodeID((juce::uint32)part.id.getIntValue())));
    EXPECT_EQ(rig.editor.getVisibleCanvasRect(), before) << "it was in view: nothing moves";
    EXPECT_EQ(rig.canvasShown, 1) << "the canvas is shown first";
}

TEST(NameLinksApp, SelectingACardOffScreenBringsItIntoView) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {6000, 4000}, nullptr);
    rig.editor.applyViewDoc({}); // adding a card may pan to it: look at the origin again
    const auto part = rig.cardNamed("Delay");
    auto* module = rig.moduleOf(part);
    ASSERT_NE(module, nullptr);
    ASSERT_FALSE(rig.editor.getVisibleCanvasRect().contains(module->getBounds().toFloat()));
    rig.links->select(part, false);
    EXPECT_TRUE(rig.editor.getVisibleCanvasRect().intersects(module->getBounds().toFloat()));
}

TEST(NameLinksApp, CommandAddsToTheSelectionAndNeverTakesACardOut) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Reverb", {500, 100}, nullptr);
    rig.links->select(rig.cardNamed("Delay"), false);
    rig.links->select(rig.cardNamed("Reverb"), true);
    EXPECT_EQ(rig.editor.getSelectionCount(), 2);
    rig.links->select(rig.cardNamed("Reverb"), true);
    EXPECT_EQ(rig.editor.getSelectionCount(), 2) << "Cmd on a selected card keeps it";
    rig.links->select(rig.cardNamed("Delay"), false);
    EXPECT_EQ(rig.editor.getSelectionCount(), 1) << "a plain click is the selection";
}

TEST(NameLinksApp, ShowingACardSelectsItAloneZoomsInAndCentresIt) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Reverb", {2400, 1500}, nullptr);
    synth::ViewDoc view;
    view.zoom = 0.4f;
    rig.editor.applyViewDoc(view);
    rig.links->select(rig.cardNamed("Delay"), false);
    const auto part = rig.cardNamed("Reverb");
    rig.links->reveal(part);
    EXPECT_EQ(rig.editor.getSelectionCount(), 1) << "shown alone";
    EXPECT_FLOAT_EQ(rig.editor.getViewDoc().zoom, 1.0f);
    auto* module = rig.moduleOf(part);
    ASSERT_NE(module, nullptr);
    const auto centre = module->getBounds().toFloat().getCentre();
    const auto seen = rig.editor.getVisibleCanvasRect().getCentre();
    EXPECT_NEAR(seen.x, centre.x, 2.0f);
    EXPECT_NEAR(seen.y, centre.y, 2.0f);
}

TEST(NameLinksApp, ATrackAndAClipSelectLikeAClickOnThem) {
    AppRig rig;
    rig.links->select({PartKind::track, juce::String(rig.keys.value), "Keys"}, false);
    EXPECT_TRUE(rig.panel.isTrackSelected(rig.keys));
    EXPECT_EQ(rig.timelineShown, 1);

    rig.links->select({PartKind::clip, juce::String(rig.intro.value), "Intro"}, false);
    EXPECT_EQ(rig.panel.getClipSelection().getSelected(), std::vector<synth::ClipId>{rig.intro});
    rig.links->select({PartKind::clip, juce::String(rig.verse.value), "Verse"}, true);
    EXPECT_EQ(rig.panel.getClipSelection().size(), 2) << "Cmd adds the clip";
    rig.links->select({PartKind::clip, juce::String(rig.verse.value), "Verse"}, true);
    EXPECT_EQ(rig.panel.getClipSelection().size(), 2);
}

TEST(NameLinksApp, LightingAPartShowsTheWashOverItAndOffTakesItAway) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    const auto part = rig.cardNamed("Delay");
    auto* module = rig.moduleOf(part);
    ASSERT_NE(module, nullptr);
    const auto before = rig.editor.getViewDoc();
    rig.links->light(part, true);
    EXPECT_EQ(rig.links->wash().litName(), "Delay");
    EXPECT_TRUE(rig.links->wash().isVisible());
    EXPECT_EQ(rig.links->wash().getBounds(), rig.host.getLocalArea(module, module->getLocalBounds()));
    EXPECT_FLOAT_EQ(rig.editor.getViewDoc().panX, before.panX) << "a hover never moves the view";
    rig.links->light(part, false);
    EXPECT_TRUE(rig.links->wash().litName().isEmpty());
}

// Regression test for FRO2799: a double click moved the view and the wash stayed where the card had been.
TEST(NameLinksApp, SelectingThePartLitTakesTheWashAway) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    const auto part = rig.cardNamed("Delay");
    rig.links->light(part, true);
    ASSERT_EQ(rig.links->wash().litName(), "Delay");
    rig.links->reveal(part);
    EXPECT_TRUE(rig.links->wash().litName().isEmpty()) << "the selection marks it now, wherever the view went";
}

TEST(NameLinksApp, APartThatIsOffScreenLightsNothing) {
    AppRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {6000, 4000}, nullptr);
    rig.editor.applyViewDoc({}); // adding a card may pan to it: look at the origin again
    const auto part = rig.cardNamed("Delay");
    rig.links->light(part, true);
    EXPECT_TRUE(rig.links->wash().litName().isEmpty());
    EXPECT_FALSE(rig.links->wash().isVisible());
}

TEST(NameLinksApp, TheHooksGoWithTheWiring) {
    {
        AppRig rig;
        EXPECT_TRUE(nl::hooks().parts != nullptr);
    }
    EXPECT_TRUE(nl::hooks().parts == nullptr) << "no dangling hooks into a canvas that is gone";
}

namespace {

namespace nl = synth::namelinks;
using nl::PartKind;
using nl::PartRef;

juce::MouseEvent eventOn(juce::Component& target, juce::Point<int> local, juce::Point<int> down, bool dragged) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), local.toFloat(),
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &target, &target, juce::Time::getCurrentTime(), down.toFloat(),
                            juce::Time::getCurrentTime(), 1, dragged);
}

struct PointRig {
    PointRig() {
        host.setSize(1600, 1000);
        host.setVisible(true);
        host.addAndMakeVisible(editor);
        host.addAndMakeVisible(panel);
        host.addAndMakeVisible(*chatRig.chat);
        editor.setBounds(0, 0, 1000, 560);
        panel.setBounds(0, 560, 1000, 440);
        chatRig.chat->setBounds(1000, 0, 600, 1000);
        panel.setTimelineDoc(&doc);
        keys = doc.addTrack(synth::TrackKind::Midi, "Keys");
        intro = doc.addClip(keys, 0.0, 4.0, "Intro");
        links = wireNameLinks(editor, panel, doc, host,
                              {[] {}, [] {}, [this] { return host.getLocalBounds().withRight(chatRig.chat->getX()); }});
        links->point().connect(*chatRig.chat);
    }
    ~PointRig() {
        links.reset();
        nl::setAppLit(std::nullopt);
    }

    synth::ui::PointOverlay& overlay() { return links->point().overlay(); }
    synth::AIChatComponent::SelectionChips& chips() { return chatRig.chat->selectionChips(); }

    PartRef cardNamed(const juce::String& name) {
        for (const auto& part : links->parts())
            if (part.kind == PartKind::card && part.name == name)
                return part;
        ADD_FAILURE() << "no card " << name;
        return {};
    }
    PartRef introClip() { return {PartKind::clip, juce::String(intro.value), "Intro"}; }
    juce::Rectangle<int> area(const PartRef& part) { return links->areaOf(part); }

    void drag(juce::Point<int> from, juce::Point<int> to) {
        auto* hit = host.getComponentAt(from);
        ASSERT_EQ(hit, &overlay()) << "the press reaches the overlay while the mode is on";
        const auto down = hit->getLocalPoint(&host, from);
        hit->mouseDown(eventOn(*hit, down, down, false));
        hit->mouseDrag(eventOn(*hit, hit->getLocalPoint(&host, to), down, true));
        hit->mouseUp(eventOn(*hit, hit->getLocalPoint(&host, to), down, true));
    }
    void click(juce::Point<int> at) {
        auto* hit = host.getComponentAt(at);
        ASSERT_EQ(hit, &overlay());
        const auto local = hit->getLocalPoint(&host, at);
        hit->mouseDown(eventOn(*hit, local, local, false));
        hit->mouseUp(eventOn(*hit, local, local, false));
    }
    void boxAround(const juce::Rectangle<int>& r) {
        drag(r.getTopLeft() + juce::Point<int>(2, 2), r.getBottomRight() - juce::Point<int>(2, 2));
    }
    void send(const juce::String& text) {
        chatRig.chat->getInputFieldForTesting().setText(text);
        chatRig.chat->triggerSend();
        synth::test::waitUntil([&] { return !chatRig.chat->isWaiting(); });
    }

    AudioEngine engine;
    juce::Component host;
    GraphEditor editor{engine};
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    plan_rig::PlanRig chatRig;
    synth::TrackId keys;
    synth::ClipId intro;
    std::unique_ptr<MainComponentNameLinks> links;
};

} // namespace

TEST_F(AIChatComponentTest, ABoxOverTwoCardsIsChipOneAndLeavesAnOutline) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Reverb", {500, 100}, nullptr);
    const auto delay = rig.area(rig.cardNamed("Delay"));
    const auto reverb = rig.area(rig.cardNamed("Reverb"));
    ASSERT_FALSE(delay.isEmpty());
    ASSERT_FALSE(reverb.isEmpty());

    rig.overlay().start();
    rig.boxAround(delay.getUnion(reverb));
    EXPECT_EQ(rig.chips().pointTexts(), "1:Delay, Reverb");
    EXPECT_EQ(rig.chips().chipTexts(), "Delay, Reverb");
    EXPECT_EQ(rig.overlay().outlineCount(), 1);
    EXPECT_TRUE(rig.overlay().isActive()) << "the mode stays on for the next box";
    EXPECT_EQ(rig.links->point().areaOf(1), delay.getUnion(reverb)) << "the outline is around what the box covers";
    EXPECT_EQ(rig.chips().chipRow->chip(0).getTitle(), "Point 1: Delay, Reverb");
}

TEST_F(AIChatComponentTest, ACableBetweenTwoCardsInTheBoxIsNamedAndOneCardAloneHasNone) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Oscillator", {100, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Filter", {500, 100}, nullptr);
    const auto from = rig.cardNamed("Oscillator");
    const auto to = rig.cardNamed("Filter");
    ASSERT_TRUE(rig.engine.getGraph().addConnection(
        {{juce::AudioProcessorGraph::NodeID((juce::uint32)from.id.getIntValue()), 0},
         {juce::AudioProcessorGraph::NodeID((juce::uint32)to.id.getIntValue()), 0}}));
    rig.editor.updateComponents();
    rig.overlay().start();
    rig.boxAround(rig.area(from).getUnion(rig.area(to)));
    EXPECT_EQ(rig.chips().pointTexts(), "1:Oscillator, Filter, cable");
    rig.boxAround(rig.area(from));
    EXPECT_EQ(rig.chips().pointTexts(), "1:Oscillator, Filter, cable|2:Oscillator") << "a card alone has no cable";
}

TEST_F(AIChatComponentTest, AClickPicksTheInnermostPartAndAClickOnNothingSaysSo) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    const auto delay = rig.area(rig.cardNamed("Delay"));
    rig.overlay().start();
    rig.click(delay.getCentre());
    EXPECT_EQ(rig.chips().pointTexts(), "1:Delay");
    rig.click({900, 540});
    EXPECT_EQ(rig.chips().pointCount(), 1) << "nothing there: no point";
    EXPECT_EQ(rig.overlay().hint(), "Nothing there to point at");
}

TEST_F(AIChatComponentTest, ABoxOverATimelineClipNamesItWithItsBars) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    const auto clip = rig.area(rig.introClip());
    ASSERT_FALSE(clip.isEmpty()) << "the clip is on screen";
    rig.overlay().start();
    rig.boxAround(clip);
    EXPECT_EQ(rig.chips().pointTexts(), "1:Intro, bars 1");
}

TEST_F(AIChatComponentTest, TheTenthBoxIsRefusedAndTheXTakesAPointAndItsOutline) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    const auto delay = rig.area(rig.cardNamed("Delay"));
    rig.overlay().start();
    for (int i = 0; i < 9; ++i)
        rig.click(delay.getCentre());
    ASSERT_EQ(rig.chips().pointCount(), 9);
    EXPECT_EQ(rig.chips().nextPointNumber(), 0);
    rig.click(delay.getCentre());
    EXPECT_EQ(rig.chips().pointCount(), 9);
    EXPECT_EQ(rig.overlay().hint(), "Up to nine per message");

    rig.chips().chipRow->removeButton(1).onClick(); // the x of point 2
    EXPECT_EQ(rig.chips().pointTexts(), "1:Delay|3:Delay|4:Delay|5:Delay|6:Delay|7:Delay|8:Delay|9:Delay");
    EXPECT_EQ(rig.overlay().outlineCount(), 8) << "its outline went with it";
    rig.click(delay.getCentre());
    EXPECT_EQ(rig.chips().pointTexts(), "1:Delay|2:Delay|3:Delay|4:Delay|5:Delay|6:Delay|7:Delay|8:Delay|9:Delay")
        << "the freed number is the next one";
}

TEST_F(AIChatComponentTest, SendCarriesThePointsInTheBlockAndTheOutlinesStayUntilTheNextPointlessSend) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.chatRig.provider->answer = "In 1 the Delay is long.";
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Reverb", {500, 100}, nullptr);
    const auto delay = rig.area(rig.cardNamed("Delay"));
    const auto reverb = rig.area(rig.cardNamed("Reverb"));
    rig.overlay().start();
    rig.boxAround(delay);
    rig.boxAround(reverb);
    ASSERT_EQ(rig.chips().pointCount(), 2);
    rig.overlay().leave();
    EXPECT_EQ(rig.overlay().outlineCount(), 2) << "outlines stay while their chips are in the field";

    rig.send("why is 1 so long next to 2?");
    EXPECT_TRUE(rig.chatRig.chat->wordRepliesForTesting().lastModelText().contains(
        "Point 1: Delay\nPoint 2: Reverb\n[End selection]\nwhy is 1 so long next to 2?"));
    EXPECT_EQ(rig.chips().pointCount(), 0) << "the chips leave with the message";
    EXPECT_EQ(rig.overlay().outlineCount(), 2) << "the outlines stay: the answer talks about them";
    EXPECT_EQ(rig.overlay().sentOutlineCount(), 2);
    EXPECT_EQ(rig.links->point().liveNumbers(), (std::vector<int>{1, 2}));

    rig.send("thanks, now something else");
    EXPECT_EQ(rig.overlay().outlineCount(), 0) << "a send with no points ends what the last one pointed at";
    EXPECT_TRUE(rig.links->point().liveNumbers().empty());
}

TEST_F(AIChatComponentTest, TheFirstNewPointOfANewMessageClearsTheSentOnesAndNumberingRestarts) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    const auto delay = rig.area(rig.cardNamed("Delay"));
    rig.overlay().start();
    rig.click(delay.getCentre());
    rig.click(delay.getCentre());
    rig.send("first");
    ASSERT_EQ(rig.overlay().sentOutlineCount(), 2);
    rig.click(delay.getCentre());
    EXPECT_EQ(rig.chips().pointTexts(), "1:Delay") << "numbering restarts at 1";
    EXPECT_EQ(rig.overlay().sentOutlineCount(), 0);
    EXPECT_EQ(rig.overlay().outlineCount(), 1);
}

TEST_F(AIChatComponentTest, ANewChatClearsEveryPointAndLeavesTheMode) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.overlay().start();
    rig.click(rig.area(rig.cardNamed("Delay")).getCentre());
    rig.chatRig.chat->startNewChat();
    EXPECT_EQ(rig.chips().pointCount(), 0);
    EXPECT_EQ(rig.overlay().outlineCount(), 0);
    EXPECT_FALSE(rig.overlay().isActive());
}

TEST_F(AIChatComponentTest, ANumberInTheReplyIsALinkWhileItsOutlineIsUpAndNamesStillLink) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.overlay().start();
    rig.click(rig.area(rig.cardNamed("Delay")).getCentre());
    const auto links = nl::linksIn("In 1 the Delay is long and in 2 it is not.");
    ASSERT_EQ(links.size(), 2u);
    EXPECT_EQ(links[0].part.kind, PartKind::point);
    EXPECT_EQ(links[1].part.kind, PartKind::card);
    rig.chips().chipRow->removeButton(0).onClick();
    EXPECT_EQ(nl::linksIn("In 1 the Delay is long").size(), 1u) << "no outline: the number is a plain number";
}

TEST_F(AIChatComponentTest, ClickingTheNumberSelectsWhatItPointsAtFirstPlainTheRestAdded) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.editor.addModuleAtCanvasPosition("Reverb", {500, 100}, nullptr);
    rig.overlay().start();
    rig.boxAround(rig.area(rig.cardNamed("Delay")).getUnion(rig.area(rig.cardNamed("Reverb"))));
    rig.editor.clearSelection();
    ASSERT_EQ(rig.editor.getSelectionCount(), 0);
    rig.links->select(nl::pointRef(1), false);
    EXPECT_EQ(rig.editor.getSelectionCount(), 2);
}

TEST_F(AIChatComponentTest, HoveringAChipANumberOrAnOutlineLightsTheOutlineAndTheNumber) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.overlay().start();
    rig.click(rig.area(rig.cardNamed("Delay")).getCentre());
    rig.overlay().leave();
    const auto outline = rig.links->point().areaOf(1);

    rig.chips().chipRow->hoverForTesting(0, true); // the pointer comes onto the chip
    EXPECT_EQ(rig.links->wash().litName(), "Point 1");
    EXPECT_EQ(rig.links->wash().getBounds(), outline);
    ASSERT_TRUE(nl::appLit().has_value());
    EXPECT_EQ(*nl::appLit(), nl::pointRef(1)) << "the 1 in the reply lights too";
    rig.chips().chipRow->hoverForTesting(0, false);
    EXPECT_TRUE(rig.links->wash().litName().isEmpty());
    EXPECT_FALSE(nl::appLit().has_value());

    rig.links->light(nl::pointRef(1), true); // the pointer comes onto a 1 in the reply
    EXPECT_EQ(rig.links->wash().litName(), "Point 1");
    rig.links->light(nl::pointRef(1), false);
    EXPECT_TRUE(rig.links->wash().litName().isEmpty());

    rig.overlay().hostListener().mouseMove(eventOn(rig.host, outline.getCentre(), outline.getCentre(), false));
    EXPECT_EQ(rig.links->wash().litName(), "Point 1") << "the pointer in the outline lights it";
    ASSERT_TRUE(nl::appLit().has_value());
    rig.overlay().hostListener().mouseMove(eventOn(rig.host, {900, 540}, {900, 540}, false));
    EXPECT_TRUE(rig.links->wash().litName().isEmpty());
    EXPECT_FALSE(nl::appLit().has_value());
}

TEST_F(AIChatComponentTest, TheKeyboardPicksTheCardTheKeysWereOnAndTheProbeSaysWhatHappened) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PointRig rig;
    rig.editor.addModuleAtCanvasPosition("Delay", {100, 100}, nullptr);
    rig.overlay().start();
    const auto tab = juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys(), 0);
    ASSERT_TRUE(rig.overlay().keyPressed(tab));
    const auto first = rig.overlay().candidateName();
    EXPECT_FALSE(first.isEmpty()) << "the first on-screen part";
    EXPECT_EQ(rig.links->wash().litName(), first) << "the candidate is lit";
    while (rig.overlay().candidateName() != "Delay" && rig.overlay().keyPressed(tab) &&
           rig.overlay().candidateName() != first)
        ;
    ASSERT_EQ(rig.overlay().candidateName(), "Delay");
    ASSERT_TRUE(rig.overlay().keyPressed(juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys(), 0)));
    EXPECT_EQ(rig.chips().pointTexts(), "1:Delay");
    EXPECT_TRUE(rig.links->wash().litName().isEmpty());

    auto* probe = rig.host.findChildWithID("aiPoint");
    ASSERT_NE(probe, nullptr);
    juce::DynamicObject state;
    synth::testmode::addProvidedState(*probe, state);
    EXPECT_EQ(state.getProperty("points").toString(), "1:Delay");
    EXPECT_EQ((int)state.getProperty("outlines"), 1);
    EXPECT_TRUE((bool)state.getProperty("active"));
}
