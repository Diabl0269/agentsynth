// PopupHostBehaviourTests.cpp -- what every popover does once it opens through PopoverSlot (Layout/PopupHost.h),
// whatever its content: it fades in once (instantly under Animations Off), a second request while it is open closes
// it and never opens another, one while it leaves does nothing, Escape (also from a text field inside it) and a press
// on its trigger fade it out once, and a press elsewhere closes it through one leaving fade. Each content class named
// in PopoverRegistry.h is built here (or exempt with its reason) and put through the same paths in the three motion
// modes; the frames of the whole open-and-close sequence must rise once and fall once (isUnimodal), which is what a
// close-and-reopen flicker breaks.
#include "../../TestWait.h"
#include "../ModuleViews/AllEqs/FakeEqListProject.h"
#include "../ModuleViews/EQCompare/FakeEqCompareSource.h"
#include "../ModuleViews/EQScan/ClashPlacesPopoverFixture.h"
#include "AudioEngine/AudioEngine.h"
#include "NativeWindowTestGuard.h"
#include "PopoverRegistry.h"
#include "PopupAlphaTrace.h"
#include "PopupTestCleanup.h"
#include "PressProbe.h"
#include "TestMode/AutomationHiding.h"
#include "TestMode/TestModeInput.h"
#include "Transport/TransportService.h"
#include "UI/Assistant/AIChatComponent/ChatChipList.h"
#include "UI/Assistant/AIChatComponent/UsageCard.h"
#include "UI/Assistant/AIChatComponent/WordReplyBox.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/DrumMachine/DrumIdeasPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/HostedOutputs/HostedOutputsPanel.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/KeyPicker/FollowKeyPicker.h"
#include "UI/Layout/KeyPicker/KeyPicker.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/MidiRemote/ActionPicker/ActionPickerComponent.h"
#include "UI/MidiRemote/AddController/AddControllerPopover.h"
#include "UI/ModuleViews/EQBandTypeMenu.h"
#include "UI/ModuleViews/EQKeyList.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/ModuleViews/ShapeEditor/ShapeStackPanel.h"
#include "UI/ModuleViews/StepGrid/StepGridChordPicker.h"
#include "UI/ModuleViews/StepGrid/StepGridRandomizePanel.h"
#include "UI/PianoRoll/Fixes/QuantiseAmountPanel.h"
#include "UI/PianoRoll/Groove/GroovePanel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"
#include "UI/Timeline/MakeASoundPanel.h"
#include "UI/Timeline/MetronomeOptionsPanel.h"
#include "UI/Timeline/MidiDestinationPicker.h"
#include "UI/Timeline/TempoChangeEditor.h"
#include "UI/Timeline/TimelineClipLaneArea/NormalizeLevelPanel.h"
#include <cstring>
#include <functional>
#include <gtest/gtest.h>
#include <iostream>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace synth::ui;
using synth::test::isNonDecreasing;
using synth::test::isNonIncreasing;
using synth::test::isUnimodal;
using synth::test::popoverUsers;

namespace {

using Factory = std::function<std::unique_ptr<juce::Component>()>;

struct ContentEntry {
    const char* name;
    Factory make;          // empty when exempt
    const char* exemption; // why it cannot be built headless; null when `make` is set
};

std::unique_ptr<juce::Component> sized(std::unique_ptr<juce::Component> content) {
    if (content->getWidth() <= 0 || content->getHeight() <= 0)
        content->setSize(280, 240);
    return content;
}

// The Outputs panel on a graph with no Hosted Plugin node: it shows its title and footer, which is all the open, close
// and fade frames need. Owns the engine and editor it points at.
struct OutputsPanelRig {
    AudioEngine engine;
    GraphEditor editor{engine};
};
struct OwnedOutputsPanel
    : private OutputsPanelRig
    , public synth::ui::HostedOutputsPanel {
    OwnedOutputsPanel()
        : synth::ui::HostedOutputsPanel(editor, juce::AudioProcessorGraph::NodeID()) {}
};

// The Knowledge card with the store it lists.
struct KnowledgeStoreRig {
    synth::KnowledgeStore store;
};
struct OwnedKnowledgeCard
    : private KnowledgeStoreRig
    , public synth::ui::KnowledgeCard {
    OwnedKnowledgeCard()
        : synth::ui::KnowledgeCard(store) {}
};

// The tempo change editor with the transport it edits.
struct TransportRig {
    synth::TransportService transport;
};
struct OwnedTempoChangeEditor
    : private TransportRig
    , public synth::ui::TempoChangeEditor {
    OwnedTempoChangeEditor()
        : synth::ui::TempoChangeEditor(transport, 4) {}
};

std::vector<ContentEntry> contentEntries() {
    const auto colourPicker = [] {
        return std::make_unique<ColourPickerPopup>(
            juce::Colours::red, nullptr, [](juce::Colour) {}, [](juce::Colour) {});
    };
    const auto matrixPicker = [] {
        std::vector<ModMatrixPicker::Item> items;
        for (int i = 1; i <= 4; ++i) {
            ModMatrixPicker::Item item;
            item.id = i;
            item.text = "Row " + juce::String(i);
            items.push_back(item);
        }
        return std::make_unique<ModMatrixPicker>("thing", std::move(items), 0, [](int) {});
    };
    const auto keyPicker = [] {
        return std::make_unique<KeyPicker>(KeyPicker::Options{}, [](std::optional<synth::MusicalScale>) {});
    };
    return {
        {"ColourPickerPopup", colourPicker, nullptr},
        {"ModMatrixPicker", matrixPicker, nullptr},
        {"ChatChipList",
         [] {
             auto list = std::make_unique<synth::ChatChipList>();
             list->setItems(
                 {{"a", synth::selectionctx::Kind::cards, "LFO 1"}, {"b", synth::selectionctx::Kind::clips, "Intro"}});
             return list;
         },
         nullptr},
        {"UsageCard",
         [] {
             auto summary = synth::UsageSummary::of(true, 7, 30);
             summary.periodStartIso = "2026-12-01";
             return std::make_unique<synth::UsageCard>(summary, [] {});
         },
         nullptr},
        {"KeyPicker", keyPicker, nullptr},
        {"MakeASoundPanel", [] { return std::make_unique<synth::ui::MakeASoundPanel>("Create adds a new track."); },
         nullptr},
        {"TempoChangeEditor", [] { return std::make_unique<OwnedTempoChangeEditor>(); }, nullptr},
        {"WordReplyBox", [] { return std::make_unique<synth::WordReplyBox>("slow filter sweep", ""); }, nullptr},
        {"EQBandTypeMenu", [] { return std::make_unique<synth::ui::EQBandTypeMenu>(synth::eq::BandType::LowCut, 24); },
         nullptr},
        {"EqEditPopover", [] { return synth::test::makeEqEditPopover(); }, nullptr},
        {"EQKeyList", [] { return std::make_unique<synth::ui::EQKeyList>(nullptr); }, nullptr},
        {"EQComparePopover", [] { return synth::test::makeComparePopover(); }, nullptr},
        {"EqClashPlacesPopover", [] { return synth::test::makeClashPlacesPopover(); }, nullptr},
        {"DrumIdeasPanel", [] { return std::make_unique<DrumIdeasPanel>([] { return DrumIdeasContext{}; }); }, nullptr},
        {"DrawShapeFlyout",
         [] { return std::make_unique<DrawShapeFlyout>(DrawShape::Free, DrawShapeFlyout::HintFn{}, [](DrawShape) {}); },
         nullptr},
        {"FormulaPanel", [] { return std::make_unique<FormulaPanel>(FormulaSetup{}); }, nullptr},
        {"ShapeStackPanel", [] { return std::make_unique<ShapeStackPanel>(ringhelpers::StackOptions{}); }, nullptr},
        {"StepGridChordPicker",
         [] {
             return std::make_unique<StepGridChordPicker>(stepgrid::chordPickerContent(60, synth::MusicalScale{}),
                                                          synth::SequencerChord{});
         },
         nullptr},
        {"StepGridRandomizePanel",
         [] {
             return std::make_unique<StepGridRandomizePanel>(synth::sequencer_ops::RandomizeSettings{},
                                                             synth::MusicalScale{});
         },
         nullptr},
        {"GroovePanel",
         [] {
             return std::make_unique<synth::ui::GroovePanel>(
                 synth::ui::GrooveOffer{"1/8",
                                        {{"Keys: Shuffle", "Off-beats on a 1/8 grid land up to 17% of a step late"},
                                         {"Bass", "Notes snap to its 1/4 grid"}},
                                        true,
                                        "Track is muted, so you won't hear it."},
                 synth::ui::GrooveChoice{});
         },
         nullptr},
        {"QuantiseAmountPanel", [] { return std::make_unique<synth::ui::QuantiseAmountPanel>("1/8", 100); }, nullptr},
        {"NormalizeLevelPanel", [] { return std::make_unique<synth::ui::NormalizeLevelPanel>(-1.0); }, nullptr},
        {"MetronomeOptionsPanel", [] { return std::make_unique<MetronomeOptionsPanel>(synth::MetronomeOptions{}, 0); },
         nullptr},
        {"MidiDestinationPicker",
         [] {
             return std::make_unique<MidiDestinationPicker>([] { return std::vector<MidiDestinationPicker::Option>{}; },
                                                            [](juce::uint32, bool) {});
         },
         nullptr},
        {"ActionPickerComponent", [] { return std::make_unique<ActionPickerComponent>(); }, nullptr},
        {"AddControllerPopover",
         [] {
             return std::make_unique<AddControllerPopover>(std::vector<AddControllerPopover::DeviceRow>{},
                                                           std::vector<synth::midi::TemplateInfo>{});
         },
         nullptr},
        {"juce::ColourSelector",
         [] {
             auto selector = std::make_unique<juce::ColourSelector>(juce::ColourSelector::showColourAtTop |
                                                                    juce::ColourSelector::showSliders);
             selector->setSize(280, 340);
             return selector;
         },
         nullptr},
        {"CardLayoutControlPanel", {}, "exempt: built from a live card's control options inside an editing session"},
        {"CardLayoutOnCardEditor", {}, "exempt: opens a session on a card of a live graph with an undo manager"},
        {"ControlStylePanel", {}, "exempt: needs a GraphEditor and one of its cards"},
        {"KnowledgeCard", [] { return std::make_unique<OwnedKnowledgeCard>(); }, nullptr},
        {"HostedOutputsPanel", [] { return std::make_unique<OwnedOutputsPanel>(); }, nullptr},
        {"AccountFlowPanel", {}, "exempt: needs the account service and its sign-in state"},
        {"DualIOPerModulePopupContent", {}, "exempt: the class is private to PreferencesSettingsTabGraphBehaviour.cpp"},
    };
}

// Offers a key to `start` and then each parent in turn, the way JUCE does, until one takes it.
bool keyReachesUp(juce::Component& start, const juce::KeyPress& key) {
    for (auto* c = &start; c != nullptr; c = c->getParentComponent())
        if (c->keyPressed(key))
            return true;
    return false;
}

enum class Mode { Full, ReduceMotion, AnimationsOff };

const char* modeName(Mode mode) {
    switch (mode) {
    case Mode::Full:
        return "Full";
    case Mode::ReduceMotion:
        return "Reduce motion";
    case Mode::AnimationsOff:
        return "Animations off";
    }
    return "";
}

// Puts the motion mode back whatever a test did to it.
struct ModeGuard {
    explicit ModeGuard(Mode mode)
        : before_(animationMode()) {
        setAnimationMode(mode == Mode::AnimationsOff  ? AnimationMode::off
                         : mode == Mode::ReduceMotion ? AnimationMode::reduced
                                                      : AnimationMode::full);
    }
    ~ModeGuard() { setAnimationMode(before_); }
    AnimationMode before_;
};

bool pumpUntil(const std::function<bool()>& done) { return done() || synth::test::waitUntil(done); }

void drainMessageQueue() {
    for (int pass = 0; pass < 3; ++pass) {
        bool reached = false;
        juce::MessageManager::callAsync([&reached] { reached = true; });
        while (!reached)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(1);
    }
}

int callOutBoxesOnDesktop() {
    int count = 0;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (dynamic_cast<juce::CallOutBox*>(desktop.getComponent(i)) != nullptr)
            ++count;
    return count;
}

juce::TextEditor* firstTextEditorIn(juce::Component& root) {
    if (auto* editor = dynamic_cast<juce::TextEditor*>(&root); editor != nullptr && editor->isShowing())
        return editor;
    for (auto* child : root.getChildren())
        if (auto* found = firstTextEditorIn(*child))
            return found;
    return nullptr;
}

juce::KeyPress escapeKey() { return juce::KeyPress(juce::KeyPress::escapeKey, juce::ModifierKeys(), 0); }

class PopupHostBehaviour : public ::testing::Test {
protected:
    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        if (nativeWindowsAbortHere())
            GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
        juce::MessageManager::getInstance();
        drainMessageQueue();
        synth::testmode::setAppInFrontForTest(true);
        PopupMotion::setAnimateOffScreenForTest(true);
        app.setBounds(0, 0, 700, 500);
        trigger.setBounds(500, 10, 80, 24);
        app.addAndMakeVisible(trigger);
        app.addToDesktop(0);
        app.setVisible(true);
    }
    void TearDown() override {
        drainMessageQueue();
        synth::test::finishPopupTest();
    }

    // Opens `entry` through a slot and records the arrival's frames; null when it did not open.
    juce::CallOutBox* openAndArrive(PopoverSlot& slot, const ContentEntry& entry, Mode mode, std::vector<float>& alphas,
                                    PopoverOptions options = {}) {
        options.trigger = &trigger;
        const auto result = slot.open([&entry] { return sized(entry.make()); }, area, &app, std::move(options));
        EXPECT_EQ(result, PopoverSlot::Result::Opened);
        auto* box = slot.box();
        EXPECT_NE(box, nullptr);
        if (box == nullptr)
            return nullptr;
        alphas.push_back(box->getAlpha());
        if (mode == Mode::AnimationsOff) {
            EXPECT_EQ(alphas.front(), 1.0f) << "with Animations off it is whole at once";
            return box;
        }
        EXPECT_LT(alphas.front(), 1.0f) << "the first frame is not already whole: it did not pop in";
        const double total = popup_motion::durationMs(popup_motion::Phase::In, mode == Mode::ReduceMotion);
        for (const double fraction : {0.25, 0.5, 0.75, 1.5}) {
            PopupMotion::stepMotionForTest(*box, total * fraction);
            alphas.push_back(box->getAlpha());
        }
        EXPECT_TRUE(isNonDecreasing(alphas)) << "it only gets more opaque on the way in";
        EXPECT_EQ(alphas.back(), 1.0f) << "and lands whole; frames " << [&] {
            std::string t;
            for (float f : alphas)
                t += std::to_string(f) + " ";
            return t;
        }();
        return box;
    }

    // Steps the live window's leaving fade and records its frames.
    std::vector<float> fadeOutFrames(juce::CallOutBox& box, Mode mode) {
        std::vector<float> frames{box.getAlpha()};
        const double total = popup_motion::durationMs(popup_motion::Phase::Out, mode == Mode::ReduceMotion);
        for (const double fraction : {0.25, 0.5, 0.75, 0.99})
            if (PopupMotion::isDismissing(box)) {
                PopupMotion::stepMotionForTest(box, total * fraction);
                frames.push_back(box.getAlpha());
            }
        return frames;
    }

    // After a close the box is gone: no slot, no window, no leaving picture.
    void expectGone(PopoverSlot& slot) {
        EXPECT_TRUE(pumpUntil([&] { return !slot.isOpen() && callOutBoxesOnDesktop() == 0; }))
            << "the popover is still there: open=" << slot.isOpen() << " boxes=" << callOutBoxesOnDesktop()
            << " trigger=" << trigger.getScreenBounds().toString() << " area=" << area.toString();
        EXPECT_TRUE(pumpUntil([] { return PopupMotion::getNumLeavingGhosts() == 0; }));
    }

    void expectOneLiveFade(PopoverSlot& slot, juce::CallOutBox& box, Mode mode, std::vector<float>& alphas) {
        if (mode == Mode::AnimationsOff) {
            expectGone(slot);
            return;
        }
        ASSERT_TRUE(PopupMotion::isDismissing(box)) << "it closed at once instead of fading";
        EXPECT_TRUE(box.isVisible());
        EXPECT_TRUE(box.isCurrentlyModal()) << "it stays modal while it fades, so the press that closed it is consumed";
        const auto frames = fadeOutFrames(box, mode);
        EXPECT_GT(frames.front(), 0.5f) << "the leave starts whole";
        EXPECT_TRUE(isNonIncreasing(frames));
        alphas.insert(alphas.end(), frames.begin(), frames.end());
        EXPECT_TRUE(isUnimodal(alphas)) << "the popover flickered between opening and closing";
        expectGone(slot);
    }

    void forEachContentAndMode(const std::function<void(const ContentEntry&, Mode)>& scenario) {
        for (const auto& entry : contentEntries()) {
            if (!entry.make)
                continue;
            for (const Mode mode : {Mode::Full, Mode::ReduceMotion, Mode::AnimationsOff}) {
                SCOPED_TRACE(std::string(entry.name) + " / " + modeName(mode));
                ModeGuard guard(mode);
                scenario(entry, mode);
                if (::testing::Test::HasFatalFailure())
                    return;
            }
        }
    }

    juce::Component app;
    juce::TextButton trigger{"Open"};
    const juce::Rectangle<int> area{200, 200, 24, 24};
};

} // namespace

TEST(PopupHostRegistry, EveryRegisteredContentHasAFactoryOrAnExemption) {
    std::set<std::string> registered;
    for (const auto& user : popoverUsers())
        for (const char* content : user.contents)
            registered.insert(content);
    std::set<std::string> built;
    std::vector<std::string> exemptions;
    for (const auto& entry : contentEntries()) {
        EXPECT_TRUE(built.insert(entry.name).second) << entry.name << " is listed twice";
        EXPECT_EQ(entry.make == nullptr, entry.exemption != nullptr) << entry.name << ": a factory or an exemption";
        if (entry.exemption != nullptr) {
            EXPECT_TRUE(std::string(entry.exemption).rfind("exempt: ", 0) == 0 && std::strlen(entry.exemption) > 14)
                << entry.name << ": give the reason as 'exempt: <reason>'";
            exemptions.push_back(std::string(entry.name) + " (" + entry.exemption + ")");
        }
    }
    for (const auto& name : registered)
        EXPECT_TRUE(built.count(name) > 0) << name << " opens in a popover but has no factory or exemption here";
    for (const auto& name : built)
        EXPECT_TRUE(registered.count(name) > 0) << name << " is no longer opened by any file in PopoverRegistry.h";
    EXPECT_LE(exemptions.size(), 5u) << "exemptions may only shrink";
    for (const auto& exemption : exemptions)
        std::cout << "[  EXEMPT  ] " << exemption << "\n";
}

TEST_F(PopupHostBehaviour, EveryContentFadesInOnceAndLandsWholeInEachMode) {
    forEachContentAndMode([this](const ContentEntry& entry, Mode mode) {
        PopoverSlot slot;
        std::vector<float> alphas;
        auto* box = openAndArrive(slot, entry, mode, alphas);
        ASSERT_NE(box, nullptr);
        EXPECT_TRUE(slot.isOpen());
        EXPECT_EQ(callOutBoxesOnDesktop(), 1);
        slot.close();
        expectOneLiveFade(slot, *box, mode, alphas);
    });
}

TEST_F(PopupHostBehaviour, ASecondRequestClosesItAndNeverOpensAnotherAndOneWhileLeavingIsIgnored) {
    forEachContentAndMode([this](const ContentEntry& entry, Mode mode) {
        PopoverSlot slot;
        std::vector<float> alphas;
        auto* box = openAndArrive(slot, entry, mode, alphas);
        ASSERT_NE(box, nullptr);
        const auto again = slot.open([&entry] { return sized(entry.make()); }, area, &app, {.trigger = &trigger});
        EXPECT_EQ(again, PopoverSlot::Result::ClosedIt) << "the opener's button closes the popover it opened";
        EXPECT_LE(callOutBoxesOnDesktop(), 1) << "a second box was opened";
        if (mode != Mode::AnimationsOff) {
            const auto whileLeaving =
                slot.open([&entry] { return sized(entry.make()); }, area, &app, {.trigger = &trigger});
            EXPECT_EQ(whileLeaving, PopoverSlot::Result::Ignored);
            EXPECT_EQ(callOutBoxesOnDesktop(), 1);
        }
        expectOneLiveFade(slot, *box, mode, alphas);

        std::vector<float> second;
        auto* reopened = openAndArrive(slot, entry, mode, second);
        EXPECT_NE(reopened, nullptr) << "after it has gone the button opens it again";
        slot.close();
        if (reopened != nullptr)
            expectOneLiveFade(slot, *reopened, mode, second);
    });
}

TEST_F(PopupHostBehaviour, EscapeFadesItOutOnceFromTheBoxAndFromATextFieldInside) {
    forEachContentAndMode([this](const ContentEntry& entry, Mode mode) {
        for (const bool fromTextField : {false, true}) {
            PopoverSlot slot;
            std::vector<float> alphas;
            auto* box = openAndArrive(slot, entry, mode, alphas);
            ASSERT_NE(box, nullptr);
            juce::TextEditor* editor = fromTextField ? firstTextEditorIn(*slot.content()) : nullptr;
            SCOPED_TRACE(std::string(fromTextField ? "from a text field" : "from the box") +
                         (editor != nullptr ? " (editor found)" : " (no editor)"));
            if (fromTextField && editor == nullptr) {
                slot.close();
                expectOneLiveFade(slot, *box, mode, alphas);
                continue; // this content has no text field
            }
            if (editor != nullptr) {
                EXPECT_TRUE(keyReachesUp(*editor, escapeKey())) << "nothing took Escape from the text field";
            } else
                EXPECT_TRUE(box->keyPressed(escapeKey()));
            if (mode != Mode::AnimationsOff) {
                box->keyPressed(escapeKey()); // a second Escape while it fades does nothing
                EXPECT_TRUE(PopupMotion::isDismissing(*box));
            }
            expectOneLiveFade(slot, *box, mode, alphas);
        }
    });
}

// The Key field and the Song key switch open their picker without a slot.
TEST_F(PopupHostBehaviour, EscapeInTheFollowKeyPickerGivesTheKeysBackToItsButton) {
    trigger.grabKeyboardFocus();
    const bool focusWorks = trigger.hasKeyboardFocus(false); // some machines give a test window no keys
    FollowKeyPicker keys;
    keys.open(trigger, {});
    auto* picker = keys.getOpenPicker();
    ASSERT_NE(picker, nullptr);
    auto* box = picker->findParentComponentOfClass<juce::CallOutBox>();
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(box->keyPressed(escapeKey()));
    EXPECT_TRUE(pumpUntil([&] { return keys.getOpenPicker() == nullptr && callOutBoxesOnDesktop() == 0; }));
    if (focusWorks)
        EXPECT_TRUE(pumpUntil([&] { return trigger.hasKeyboardFocus(false); }));
}

TEST_F(PopupHostBehaviour, APressOnTheTriggerOrItsAreaClosesItThroughOneFadeAndIsConsumed) {
    forEachContentAndMode([this](const ContentEntry& entry, Mode mode) {
        for (const auto where : {trigger.getScreenBounds().getCentre(), area.getCentre()}) {
            PopoverSlot slot;
            std::vector<float> alphas;
            auto* box = openAndArrive(slot, entry, mode, alphas);
            ASSERT_NE(box, nullptr);
            synth::ui::setSyntheticPointer(where);
            box->inputAttemptWhenModal();
            if (mode != Mode::AnimationsOff)
                box->inputAttemptWhenModal(); // a second press while it fades does nothing
            expectOneLiveFade(slot, *box, mode, alphas);
        }
    });
}

TEST_F(PopupHostBehaviour, APressElsewhereClosesItThroughOneLeavingFade) {
    forEachContentAndMode([this](const ContentEntry& entry, Mode mode) {
        PopoverSlot slot;
        std::vector<float> alphas;
        auto* box = openAndArrive(slot, entry, mode, alphas);
        ASSERT_NE(box, nullptr);
        synth::ui::setSyntheticPointer(juce::Point<int>(650, 450));
        box->inputAttemptWhenModal();
        if (mode != Mode::AnimationsOff) {
            ASSERT_TRUE(pumpUntil([] { return PopupMotion::getNumLeavingGhosts() > 0; })) << "it just vanished";
            EXPECT_EQ(PopupMotion::getNumLeavingGhosts(), 1) << "one fade, not two";
            std::vector<float> frames;
            for (const double ms : {0.0, 30.0, 60.0, 90.0, 200.0}) {
                PopupMotion::stepLeavingGhostsForTest(ms);
                const auto ghosts = PopupMotion::getLeavingGhostsForTest();
                if (!ghosts.empty())
                    frames.push_back(ghosts.front()->getAlpha());
            }
            ASSERT_GE(frames.size(), 2u);
            EXPECT_GT(frames.front(), 0.5f) << "the picture starts whole";
            EXPECT_TRUE(isNonIncreasing(frames));
            alphas.insert(alphas.end(), frames.begin(), frames.end());
            EXPECT_TRUE(isUnimodal(alphas)) << "the popover flickered between opening and closing";
        }
        expectGone(slot);
    });
}

// The points of a call-out's window that it does not draw: the corners of the window outside the bubble's rounded
// corners, and the strip on each side of the arrow (between the window's edge and the bubble). In box coordinates.
std::vector<juce::Point<int>> pointsOutsideTheBubble(juce::CallOutBox& box, juce::Rectangle<int> pointedAt) {
    const int w = box.getWidth();
    const int h = box.getHeight();
    std::vector<juce::Point<int>> candidates{{0, 0}, {w - 1, 0}, {0, h - 1}, {w - 1, h - 1}};
    const auto tip =
        box.getLocalBounds().reduced(1).getConstrainedPoint(box.getLocalPoint(nullptr, pointedAt.getCentre()));
    const bool onTopOrBottom = tip.y <= 1 || tip.y >= h - 2;
    const int inward = tip.y <= 1 || tip.x <= 1 ? 3 : -3;
    for (const int side : {-1, 1})
        candidates.push_back(onTopOrBottom ? juce::Point<int>(tip.x + side * 24, tip.y + inward)
                                           : juce::Point<int>(tip.x + inward, tip.y + side * 24));
    std::vector<juce::Point<int>> outside;
    for (const auto p : candidates)
        if (box.getLocalBounds().contains(p) && !box.juce::CallOutBox::hitTest(p.x, p.y))
            outside.push_back(p);
    return outside;
}

// Regression test for FRO2299: a press in the strip beside a call-out's arrow belonged to no component, so the window
// swallowed it and the popover stayed open. Each such point is pressed through the window's peer (the real event path)
// on every popover content: the popover closes, and the press lands on the window under it.
TEST_F(PopupHostBehaviour, APressInItsWindowButOutsideTheBubbleClosesItAndLandsBeneath) {
    // The app window covers every display here, so each press outside a bubble (a tall content's opens past the
    // default window's edge) has the probe under it.
    app.setBounds(app.getBounds().getUnion(juce::Desktop::getInstance().getDisplays().getTotalBounds(true)));
    synth::test::PressProbe beneath;
    beneath.setBounds(app.getLocalBounds());
    app.addAndMakeVisible(beneath);
    beneath.toBack();
    ModeGuard guard(Mode::AnimationsOff);
    const synth::test::IgnoreWindowOrder order;
    int sideOfArrowPressed = 0;
    for (const auto& entry : contentEntries()) {
        if (!entry.make)
            continue;
        SCOPED_TRACE(entry.name);
        std::vector<juce::Point<int>> points;
        {
            PopoverSlot slot;
            std::vector<float> alphas;
            auto* box = openAndArrive(slot, entry, Mode::AnimationsOff, alphas);
            ASSERT_NE(box, nullptr);
            points = pointsOutsideTheBubble(*box, area);
            // A press over the trigger or the pointed-at area closes the popover and is consumed (its own tests).
            std::erase_if(points, [&](juce::Point<int> p) {
                const auto at = box->localPointToGlobal(p);
                return trigger.getScreenBounds().contains(at) || area.contains(at);
            });
            slot.close();
            expectGone(slot);
        }
        ASSERT_GE(points.size(), 2u) << "the window has room outside the bubble";
        sideOfArrowPressed += (int)points.size() > 4 ? 1 : 0;
        for (const auto local : points) {
            SCOPED_TRACE(local.toString());
            PopoverSlot slot;
            std::vector<float> alphas;
            auto* box = openAndArrive(slot, entry, Mode::AnimationsOff, alphas);
            ASSERT_NE(box, nullptr);
            const auto screen = box->localPointToGlobal(local);
            const int downsBefore = beneath.downs;
            juce::String error;
            ASSERT_TRUE(synth::testmode::click(*box, local, synth::testmode::Button::left, 1, {}, error))
                << error.toStdString();
            expectGone(slot);
            EXPECT_TRUE(pumpUntil([&] { return beneath.downs == downsBefore + 1; }))
                << "the press did not land on the window under the popover";
            EXPECT_EQ(beneath.downs, beneath.ups) << "it landed as a whole click";
            EXPECT_EQ(beneath.lastDown, screen) << "where it was aimed";
        }
    }
    EXPECT_GT(sideOfArrowPressed, 0) << "no content left a strip beside its arrow: the sweep missed what it guards";
}

TEST_F(PopupHostBehaviour, APressOnTheBubbleOrItsArrowKeepsItOpen) {
    synth::test::PressProbe beneath;
    beneath.setBounds(app.getLocalBounds());
    app.addAndMakeVisible(beneath);
    beneath.toBack();
    ModeGuard guard(Mode::AnimationsOff);
    const synth::test::IgnoreWindowOrder order;
    PopoverSlot slot;
    std::vector<float> alphas;
    auto* box = openAndArrive(slot, contentEntries().front(), Mode::AnimationsOff, alphas);
    ASSERT_NE(box, nullptr);
    const auto content = box->getChildComponent(0)->getBounds();
    const auto tip =
        box->getLocalBounds().reduced(1).getConstrainedPoint(box->getLocalPoint(nullptr, area.getCentre()));
    const auto inward = (box->getLocalBounds().getCentre() - tip).toFloat();
    const auto onArrow = tip + (inward / inward.getDistanceFromOrigin() * 5.0f).roundToInt();
    for (const auto local : {juce::Point<int>(content.getCentreX(), content.getY() - 2), onArrow}) {
        SCOPED_TRACE(local.toString());
        ASSERT_TRUE(box->juce::CallOutBox::hitTest(local.x, local.y)) << "the point is on the bubble";
        juce::String error;
        ASSERT_TRUE(synth::testmode::click(*box, local, synth::testmode::Button::left, 1, {}, error))
            << error.toStdString();
        drainMessageQueue();
        EXPECT_TRUE(slot.isOpen());
        EXPECT_TRUE(box->isCurrentlyModal());
        EXPECT_EQ(beneath.downs, 0);
    }
    slot.close();
    expectGone(slot);
}

TEST_F(PopupHostBehaviour, APressWhileTheOpeningHoldIsStillDownIsNotADismissal) {
    ModeGuard guard(Mode::Full);
    bool holdDown = true;
    PopoverSlot slot;
    const auto result = slot.open([] { return sized(std::make_unique<juce::Component>()); }, area, &app,
                                  {.trigger = &trigger, .holdGestureDown = [&holdDown] { return holdDown; }});
    ASSERT_EQ(result, PopoverSlot::Result::Opened);
    auto* box = slot.box();
    ASSERT_NE(box, nullptr);
    synth::ui::setSyntheticPointer(juce::Point<int>(650, 450));
    box->inputAttemptWhenModal();
    EXPECT_TRUE(box->isVisible()) << "the release that ends the opening press must not close it";
    EXPECT_TRUE(slot.isOpen());
    holdDown = false;
    box->inputAttemptWhenModal();
    expectGone(slot);
}

namespace {

// juce gives no hover tip outside the foreground app, and a CI test process never is; a hidden automation process
// counts as foreground, so the real tip path runs on every platform.
struct TipsCountAsForeground {
    TipsCountAsForeground() {
        juce::ComponentPeer::hideWindowsForAutomation = true;
        juce::ComponentPeer::ignoreWindowOrderForHitTests =
            true; // as the automation launch does: a hover finds its window
    }
    ~TipsCountAsForeground() {
        juce::ComponentPeer::hideWindowsForAutomation = previous;
        juce::ComponentPeer::ignoreWindowOrderForHitTests = previousOrder;
    }
    const bool previous = juce::ComponentPeer::hideWindowsForAutomation;
    const bool previousOrder = juce::ComponentPeer::ignoreWindowOrderForHitTests;
};

void collectTipCarriers(juce::Component& root, std::vector<juce::Component*>& into) {
    if (auto* client = dynamic_cast<juce::TooltipClient*>(&root);
        client != nullptr && client->getTooltip().isNotEmpty())
        into.push_back(&root);
    for (auto* child : root.getChildren())
        collectTipCarriers(*child, into);
}

AppTooltipWindow* tooltipWindowOf(juce::Component& box) {
    for (auto* child : box.getChildren())
        if (auto* tip = dynamic_cast<AppTooltipWindow*>(child))
            return tip;
    return nullptr;
}

} // namespace

// Regression test for FRO1729: a popover is its own native window, so the main window's tooltip window drew its tips
// under it and nothing in a popover ever showed one. The tip text was asserted as a string, never as a shown tip.
TEST_F(PopupHostBehaviour, EveryContentWithATipHostsATooltipWindowAboveItInItsOwnWindow) {
    TipsCountAsForeground foreground;
    int withTips = 0;
    for (const auto& entry : contentEntries()) {
        if (!entry.make)
            continue;
        SCOPED_TRACE(entry.name);
        ModeGuard guard(Mode::AnimationsOff);
        PopoverSlot slot;
        std::vector<float> alphas;
        auto* box = openAndArrive(slot, entry, Mode::AnimationsOff, alphas);
        ASSERT_NE(box, nullptr);
        auto* tip = tooltipWindowOf(*box);
        ASSERT_NE(tip, nullptr) << "the popover has no tooltip window of its own: its tips draw under it";
        EXPECT_EQ(tip->getTopLevelComponent(), box) << "the tip must live in the popover's window";
        EXPECT_EQ(box->getIndexOfChildComponent(tip), box->getNumChildComponents() - 1) << "above the content";
        std::vector<juce::Component*> carriers;
        collectTipCarriers(*slot.content(), carriers);
        for (auto* carrier : carriers) {
            EXPECT_EQ(carrier->getTopLevelComponent(), tip->getTopLevelComponent());
            EXPECT_EQ(tip->getTipFor(*carrier), dynamic_cast<juce::TooltipClient*>(carrier)->getTooltip())
                << carrier->getName() << ": its tip is not served";
        }
        withTips += carriers.empty() ? 0 : 1;
        slot.close();
        expectGone(slot);
    }
    EXPECT_GE(withTips, 3) << "the sweep found almost no tip to check";
}

// Regression test for FRO1729: the greyed "Play the scale" row says why while the song plays. The real pointer events
// go through the popup's peer; the tip must show in the popup, naming the reason.
TEST_F(PopupHostBehaviour, TheGreyedPlayTheScaleRowShowsItsReasonWhenHovered) {
    TipsCountAsForeground foreground;
    ModeGuard guard(Mode::AnimationsOff);
    PopoverSlot slot;
    ASSERT_EQ(slot.open(
                  [] {
                      auto picker =
                          std::make_unique<KeyPicker>(KeyPicker::Options{}, [](std::optional<synth::MusicalScale>) {});
                      picker->setPlayScale(true, true, true, [](bool) {});
                      return sized(std::move(picker));
                  },
                  area, &app, {.trigger = &trigger}),
              PopoverSlot::Result::Opened);
    auto* box = slot.box();
    ASSERT_NE(box, nullptr);
    auto* row = box->findChildWithID("keyPickerPlayScale");
    if (row == nullptr)
        for (auto* c : box->getChildren())
            if (row == nullptr)
                row = c->findChildWithID("keyPickerPlayScale");
    ASSERT_NE(row, nullptr);
    ASSERT_FALSE(row->isEnabled());
    auto* tip = tooltipWindowOf(*box);
    ASSERT_NE(tip, nullptr);
    juce::String error;
    // The pointer is put back on the row every turn: juce re-reads the user's real cursor now and then, which would
    // move the hover off the row on a machine someone is using.
    const auto hover = [&] {
        return synth::testmode::sendMouse({row, row->getLocalBounds().getCentre(), {}, false}, error);
    };
    ASSERT_TRUE(hover()) << error;
    const auto text = [tip] {
        auto state = juce::DynamicObject::Ptr(new juce::DynamicObject());
        tip->addTestModeState(*state);
        return state->getProperty("tipText").toString();
    };
    EXPECT_TRUE(pumpUntil([&] { return hover() && tip->isVisible() && text().isNotEmpty(); })) << "no tip was shown";
    EXPECT_EQ(text(), "The scale is not played while the song is playing. Stop playback to hear it.");
    EXPECT_TRUE(box->getLocalBounds().contains(tip->getBounds())) << "the tip is cut off by the popup's window";
    synth::ui::clearSyntheticPointer();
    slot.close();
    expectGone(slot);
}

// Regression test for FRO3099: a control squeezed to no width opened its popup on another display.
TEST(PopupAnchorArea, AnEmptyRectangleKeepsItsPlaceAndGainsAPixel) {
    EXPECT_EQ(synth::ui::popupAnchorArea({337, 79, 0, 24}), juce::Rectangle<int>(337, 79, 1, 24));
    EXPECT_EQ(synth::ui::popupAnchorArea({440, 109, 0, 0}), juce::Rectangle<int>(440, 109, 1, 1));
    EXPECT_EQ(synth::ui::popupAnchorArea({10, 20, 30, 40}), juce::Rectangle<int>(10, 20, 30, 40));
}

namespace {

struct GrowingContent final
    : juce::Component
    , PopoverContent {
    GrowingContent() { setSize(290, 280); }
    juce::Point<int> largestSize() const override { return {700, 400}; }
};

} // namespace

// Regression test for FRO3240: a box that grew jumped from under its button to beside it, at the size where the other
// side came nearer.
TEST_F(PopupHostBehaviour, ContentThatGrowsStaysOnOneSideOfItsButtonAndNeverJumps) {
    ModeGuard guard(Mode::AnimationsOff);
    const auto screen =
        juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.getLargestIntegerWithin();
    if (screen.getWidth() < 900 || screen.getHeight() < 500)
        GTEST_SKIP() << "the screen is too small for the box";
    for (const float down : {0.0f, 0.3f, 0.5f, 0.7f, 1.0f})
        for (const float across : {0.0f, 0.5f, 1.0f}) {
            SCOPED_TRACE(juce::String(across) + " across, " + juce::String(down) + " down");
            const juce::Rectangle<int> button(screen.getX() + (int)(across * (float)(screen.getWidth() - 24)),
                                              screen.getY() + (int)(down * (float)(screen.getHeight() - 24)), 24, 24);
            PopoverSlot slot;
            ASSERT_EQ(slot.open([] { return std::make_unique<GrowingContent>(); }, button, &app, {}),
                      PopoverSlot::Result::Opened);
            auto* content = slot.content();
            ASSERT_NE(content, nullptr);
            auto before = content->getScreenBounds();
            constexpr int kSteps = 41;
            for (int i = 1; i <= kSteps; ++i) {
                content->setSize(290 + 10 * i, 280 + 120 * i / kSteps);
                const auto now = content->getScreenBounds();
                EXPECT_TRUE(screen.contains(now)) << now.toString();
                for (const int moved : {now.getX() - before.getX(), now.getRight() - before.getRight(),
                                        now.getY() - before.getY(), now.getBottom() - before.getBottom()})
                    EXPECT_LE(std::abs(moved), 14) << "it jumped at step " << i;
                before = now;
            }
            slot.close();
            expectGone(slot);
        }
}

namespace {

struct FixedContent final : juce::Component {
    FixedContent() { setSize(250, 200); }
};

juce::Rectangle<int> primaryScreen() {
    return juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.getLargestIntegerWithin();
}

std::unique_ptr<juce::Component> longCompareList(synth::test::FakeEqCompareSource& source) {
    for (int i = 0; i < 30; ++i)
        source.add("Track " + juce::String(i));
    return std::make_unique<EQComparePopover>(std::make_shared<EQCompareModel>(source, "eq"));
}

} // namespace

TEST_F(PopupHostBehaviour, APopoverAskedToOpenAboveDoesAndTheDefaultKeepsItsSide) {
    ModeGuard guard(Mode::AnimationsOff);
    const auto screen = primaryScreen();
    if (screen.getHeight() < 700)
        GTEST_SKIP() << "the screen is too short for a box on either side";
    const juce::Rectangle<int> button(screen.getCentreX(), screen.getCentreY(), 80, 22);
    for (const bool above : {true, false}) {
        SCOPED_TRACE(above ? "above" : "default");
        PopoverOptions options;
        options.preferAbove = above;
        PopoverSlot slot;
        ASSERT_EQ(slot.open([] { return std::make_unique<FixedContent>(); }, button, &app, options),
                  PopoverSlot::Result::Opened);
        const auto shown = slot.content()->getScreenBounds();
        EXPECT_EQ(shown.getBottom() <= button.getY(), above) << shown.toString();
        slot.close();
        expectGone(slot);
    }
}

TEST_F(PopupHostBehaviour, APopoverAskedToOpenAtTheRightDoesWhereItFits) {
    ModeGuard guard(Mode::AnimationsOff);
    const auto screen = primaryScreen();
    for (const bool room : {true, false}) {
        SCOPED_TRACE(room ? "room" : "no room");
        const juce::Rectangle<int> button(room ? screen.getX() + 40 : screen.getRight() - 40, screen.getCentreY(), 26,
                                          17);
        PopoverOptions options;
        options.preferRight = true;
        PopoverSlot slot;
        ASSERT_EQ(slot.open([] { return std::make_unique<FixedContent>(); }, button, &app, options),
                  PopoverSlot::Result::Opened);
        const auto shown = slot.content()->getScreenBounds();
        EXPECT_EQ(shown.getX() >= button.getRight(), room) << shown.toString();
        EXPECT_TRUE(screen.contains(shown)) << shown.toString();
        slot.close();
        expectGone(slot);
    }
}

TEST_F(PopupHostBehaviour, TheCompareListShortensItselfToFitAboveAndGivesUpBelowSixRows) {
    ModeGuard guard(Mode::AnimationsOff);
    const auto screen = primaryScreen();
    if (screen.getHeight() < 700)
        GTEST_SKIP() << "the screen is too short";
    synth::test::FakeEqCompareSource source;
    const int whole = longCompareList(source)->getHeight();
    constexpr int kRow = EQComparePopover::kRowHeight;
    struct Case {
        int roomAbove;
        bool above;
        bool shortened;
    };
    for (const auto [roomAbove, above, shortened] :
         {Case{whole + 100, true, false}, Case{whole - 3 * kRow, true, true}, Case{5 * kRow, false, false}}) {
        SCOPED_TRACE(juce::String(roomAbove) + " px above");
        const juce::Rectangle<int> button(screen.getCentreX(), screen.getY() + roomAbove, 80, 22);
        PopoverOptions options;
        options.preferAbove = true;
        PopoverSlot slot;
        ASSERT_EQ(slot.open([&source] { return longCompareList(source); }, button, &app, options),
                  PopoverSlot::Result::Opened);
        const auto shown = slot.content()->getScreenBounds();
        EXPECT_EQ(shown.getBottom() <= button.getY(), above) << shown.toString();
        EXPECT_EQ(shown.getHeight() < whole, shortened) << shown.getHeight() << " of " << whole;
        EXPECT_TRUE(screen.contains(shown)) << shown.toString();
        slot.close();
        expectGone(slot);
    }
}
