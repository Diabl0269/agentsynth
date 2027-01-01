// The Snapshots button and its floating panel: which cards have it, the panel's life beside its card, and that every
// edit in it is one undo step.
#include "Modules/Shapes/MorphShapes.h"
#include "SnapshotsCardRig.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"

using namespace snapshot_test;
using synth::ui::MorphMap;

namespace {
constexpr float kNear = 0.02f;

juce::Component* named(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = named(*child, id))
            return found;
    return nullptr;
}

const juce::StringArray& typesWithSnapshots() {
    static const juce::StringArray types{"Noise",
                                         "Distortion",
                                         "Delay",
                                         "Chorus",
                                         "Phaser",
                                         "Flanger",
                                         "Filter",
                                         "Oscillator",
                                         "Wavetable",
                                         "VCA",
                                         "ADSR",
                                         "Reverb",
                                         "Compressor",
                                         "Limiter",
                                         "Gate",
                                         "Bitcrusher",
                                         "Pitch Shifter",
                                         "Ring Modulator",
                                         "Multiband Compressor",
                                         "Parametric EQ",
                                         "Math",
                                         "Comparator",
                                         "Sample & Hold",
                                         "Envelope Follower",
                                         "LFO",
                                         "Sampler",
                                         "Pluck",
                                         "Mallet",
                                         "Drum Kit"};
    return types;
}
} // namespace

TEST(SnapshotsButton, IsOnTheCardsWhoseModuleHoldsSnapshotsAndOnNoOther) {
    const auto& with = typesWithSnapshots();
    int found = 0;
    for (const auto& type : cardbody_test::libraryTypes()) {
        auto processor = synth::AIStateMapper::createModule(type);
        if (processor == nullptr)
            continue;
        cardbody_test::CardCanvas canvas;
        const auto id = canvas.add(std::move(processor), 40, 40);
        canvas.editor.updateComponents();
        auto* card = canvas.card(id);
        if (card == nullptr)
            continue;
        const auto* button = named(*card, "snapshotsButton");
        const bool has = button != nullptr;
        EXPECT_EQ(has, with.contains(type)) << type;
        if (has) // a card straight from the library, before anything lays it out again
            EXPECT_GE(button->getWidth(), 18) << type;
        found += has ? 1 : 0;
    }
    EXPECT_EQ(found, with.size());
}

// A reopened project, a paste and an undone delete all build the card with its snapshots already there.
TEST(SnapshotsButton, ACardBuiltWithSnapshotsLooksLikeOneWithout) {
    for (const auto& type : typesWithSnapshots()) {
        cardbody_test::CardCanvas canvas;
        auto bare = synth::AIStateMapper::createModule(type);
        auto saved = synth::AIStateMapper::createModule(type);
        auto& snapshots = *dynamic_cast<ModuleBase&>(*saved).getSnapshots();
        snapshots.setList({snapshots.capture("One"), snapshots.capture("Two")});
        const auto bareId = canvas.add(std::move(bare), 40, 40);
        const auto savedId = canvas.add(std::move(saved), 1000, 40);
        canvas.editor.updateComponents();
        auto *bareCard = canvas.card(bareId), *savedCard = canvas.card(savedId);
        ASSERT_TRUE(bareCard != nullptr && savedCard != nullptr) << type;
        // Storing the first snapshot on an open card gives the card the same body, a Pitch jack's row included.
        auto& stored = *dynamic_cast<ModuleBase&>(*canvas.processor(bareId)).getSnapshots();
        bareCard->getSnapshotsCard()->poll();
        if (stored.addedPitchChannel() < 0)
            EXPECT_EQ(savedCard->getHeight(), bareCard->getHeight()) << type;
        const int before = bareCard->getHeight();
        stored.setList({stored.capture("One"), stored.capture("Two")});
        bareCard->getSnapshotsCard()->poll();
        EXPECT_EQ(savedCard->getHeight(), bareCard->getHeight()) << type << " drawn while open";
        stored.setList({});
        bareCard->getSnapshotsCard()->poll();
        EXPECT_EQ(bareCard->getHeight(), before) << type << " without its snapshots again";
        EXPECT_EQ(named(*savedCard, "cardMoreRow") != nullptr, named(*bareCard, "cardMoreRow") != nullptr)
            << type << " lists the Snap parameters under More controls";
    }
}

TEST(SnapshotsButton, IsTheLeftmostHeaderChipAndTheTitleStopsShortOfIt) {
    CardRig rig;
    auto& button = rig.feature().button();
    EXPECT_TRUE(button.isVisible());
    EXPECT_GE(button.getWidth(), 18);
    EXPECT_EQ(button.getTooltip().isNotEmpty(), true);
    EXPECT_EQ(button.getTitle(), "Snapshots");
    for (auto* child : rig.card().getChildren())
        if (auto* other = dynamic_cast<juce::Button*>(child);
            other != nullptr && other != &button && other->isVisible() &&
            other->getBounds().getCentreY() < ModuleComponent::kHeaderHeight) {
            EXPECT_LE(button.getRight(), other->getX() + 4) << other->getComponentID() << " is left of the button";
            EXPECT_FALSE(button.getBounds().reduced(3).intersects(other->getBounds().reduced(3)));
        }
    const auto title = synth::ui::SnapshotsCard::titleArea(&rig.feature(), rig.card().getLocalBounds().toFloat());
    EXPECT_LE(title.getRight() - 12.0f, (float)button.getX() + 4.0f);
}

TEST(SnapshotsButton, ALongNameIsReadableInTheTooltip) {
    CardRig rig;
    rig.node(kDelayUuid)->properties.set("displayName", "A very long name for a delay that no header can hold");
    rig.tick();
    EXPECT_TRUE(rig.feature().cutsTitleAt({40, 10}));
    EXPECT_FALSE(rig.feature().cutsTitleAt({40, ModuleComponent::kHeaderHeight + 40}));
}

// A click made in code is a posted message. The rig once pumped a fixed 20 ms for it, which a loaded machine used up on
// the messages in front, and the next line read a panel that was not there.
TEST(SnapshotsPanel, AClickBehindSlowMessagesStillOpensIt) {
    CardRig rig;
    for (int i = 0; i < 12; ++i)
        juce::MessageManager::callAsync([] { juce::Thread::sleep(10); });
    rig.openPanel();
    EXPECT_TRUE(rig.feature().isOpen());
    EXPECT_NE(rig.feature().panel(), nullptr);
}

TEST(SnapshotsPanel, TheButtonOpensAndClosesItAndTheCardKeepsItsSize) {
    CardRig rig;
    const auto card = rig.card().getBounds();
    rig.openPanel();
    ASSERT_TRUE(rig.feature().isOpen());
    EXPECT_TRUE(rig.feature().button().getToggleState());
    EXPECT_TRUE(rig.panel().isVisible());
    EXPECT_EQ(rig.card().getBounds(), card);
    const auto body = rig.panel().getBounds().reduced(synth::ui::SnapshotsPanel::kMargin);
    EXPECT_EQ(body.getWidth(), 278);
    EXPECT_EQ(body.getHeight(), rig.panel().bodyHeight());
    EXPECT_GT(body.getHeight(), synth::ui::SnapshotsPanel::kBodyHeight) << "two snapshots: the notes' section too";
    EXPECT_EQ(body.getX(), card.getRight() + 12);
    rig.click(rig.feature().button());
    EXPECT_FALSE(rig.feature().isOpen());
    EXPECT_FALSE(rig.panel().isVisible());
    EXPECT_FALSE(rig.feature().button().getToggleState());
}

TEST(SnapshotsPanel, EscCmdWAndItsCloseButtonCloseItAndGiveTheKeysBackToTheButton) {
    CardRig rig;
    rig.card().setRecordFocusForTest(true);
    const auto closes = [&](const char* how, const std::function<void()>& act) {
        rig.openPanel();
        ASSERT_TRUE(rig.feature().isOpen()) << how;
        act();
        EXPECT_FALSE(rig.feature().isOpen()) << how;
        EXPECT_EQ(rig.card().getRecordedFocusForTest(), &rig.feature().button()) << how;
    };
    closes("Esc in the panel", [&] { rig.panel().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); });
    closes("Cmd+W in the panel",
           [&] { rig.panel().keyPressed(juce::KeyPress('w', juce::ModifierKeys::commandModifier, 0)); });
    closes("Esc on the card", [&] { rig.card().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); });
    closes("Esc on the canvas", [&] { rig.editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); });
    closes("the close button", [&] { rig.click(rig.panel().closeButton()); });
}

TEST(SnapshotsPanel, OneIsOpenAtATimeAndItFollowsItsCard) {
    CardRig rig;
    auto* noise = rig.cardOf("b0510000-0000-0000-0000-000000000001");
    ASSERT_NE(noise->getSnapshotsCard(), nullptr);
    rig.openPanel();
    const auto offset = rig.panel().getPosition() - rig.card().getPosition();
    rig.card().setTopLeftPosition(760, 90);
    EXPECT_EQ(rig.panel().getPosition() - rig.card().getPosition(), offset);
    rig.click(noise->getSnapshotsCard()->button());
    EXPECT_TRUE(noise->getSnapshotsCard()->isOpen());
    EXPECT_FALSE(rig.feature().isOpen());
    EXPECT_EQ(rig.panels().openCard(), noise->getSnapshotsCard());
}

// The panel holds attachments to the module's parameters: it may not outlive them by any route.
TEST(SnapshotsPanel, GoesWithItsModuleAndComesBackWhenItsCardIsRebuilt) {
    CardRig rig;
    rig.openPanel();
    rig.editor->deleteModule(&rig.card());
    rig.editor->updateComponents();
    EXPECT_EQ(named(*rig.editor, "snapshotsPanel"), nullptr);
    EXPECT_EQ(rig.panels().openCard(), nullptr);
    rig.undo.undo();
    rig.editor->updateComponents();
    ASSERT_NE(rig.cardOf(kDelayUuid), nullptr);
    rig.tick();

    rig.openPanel();
    rig.editor->detachAllModuleComponents();
    EXPECT_EQ(named(*rig.editor, "snapshotsPanel"), nullptr);
    rig.editor->updateComponents();
    EXPECT_TRUE(rig.feature().isOpen()) << "a rebuilt card shows its panel again";

    rig.engine.getGraph().clear();
    rig.editor->updateComponents();
    EXPECT_EQ(named(*rig.editor, "snapshotsPanel"), nullptr);
}

TEST(SnapshotsPanel, WithNothingSavedItShowsAddAndTheHintAndOneSnapshotShowsNoKnobs) {
    CardRig rig(/*bare=*/true);
    rig.openPanel();
    auto& panel = rig.panel();
    EXPECT_FALSE(rig.feature().button().isGlyphFilled());
    EXPECT_TRUE(panel.addButton().isVisible());
    EXPECT_TRUE(panel.isHintShown());
    EXPECT_FALSE(panel.map().isVisible());
    EXPECT_FALSE(panel.isKnobShown(0));

    rig.click(panel.addButton());
    EXPECT_TRUE(rig.feature().button().isGlyphFilled());
    EXPECT_FALSE(panel.isHintShown());
    EXPECT_TRUE(panel.map().isVisible());
    EXPECT_EQ(panel.map().getNumDots(), 1);
    EXPECT_FALSE(panel.isKnobShown(0));

    rig.turnKnob(rig.knob("feedback"), -60);
    rig.playFor(30);
    const float turned = rig.param("feedback").getValue();
    rig.click(panel.addButton());
    EXPECT_EQ(rig.names(), juce::StringArray({"Snapshot 1", "Snapshot 2"}));
    EXPECT_TRUE(panel.isKnobShown(0));
    EXPECT_TRUE(panel.isKnobShown(1));
    EXPECT_FALSE(panel.isKnobShown(2));
    const auto& list = rig.snapshots().list();
    const auto slot = [&] {
        const auto& params = rig.snapshots().params();
        return (size_t)(std::find(params.begin(), params.end(), &rig.param("feedback")) - params.begin());
    }();
    EXPECT_NEAR(list[1].values[slot], turned, 1.0e-4f);
    EXPECT_GT(std::abs(list[0].values[slot] - turned), 0.05f) << "the turn went into the first snapshot too";
    rig.playFor(30);
    EXPECT_NEAR(rig.param("feedback").getValue(), turned, 1.0e-3f) << "adding a snapshot changed the sound";
}

TEST(SnapshotsPanel, EveryEditIsOneUndoStepAndRedoesExactly) {
    using Edit = std::pair<const char*, std::function<void(CardRig&)>>;
    const auto dotAt = [](CardRig& r, int i) { return r.panel().map().getDotCentre(i); };
    const std::vector<Edit> edits = {
        {"add", [](CardRig& r) { r.click(r.panel().addButton()); }},
        {"double-click add", [](CardRig& r) { r.panel().map().onAddAt(0.5f, 0.2f); }},
        {"move a dot", [&](CardRig& r) { r.drag(r.panel().map(), dotAt(r, 0), {30.0f, 25.0f}); }},
        {"move the ring",
         [](CardRig& r) {
             auto& map = r.panel().map();
             r.drag(map, map.getCursorCentre(), {30.0f, 25.0f});
         }},
        {"rename", [](CardRig& r) { r.panel().map().onRenameDot(0, "Quiet"); }},
        {"delete", [](CardRig& r) { r.panel().map().onDeleteDot(0); }},
        {"recolour",
         [](CardRig& r) {
             r.panel().map().onPreviewDotColour(0, juce::Colours::red);
             r.panel().map().onCommitDotColour(0, std::nullopt, juce::Colours::hotpink.getARGB());
         }},
        {"card knob", [](CardRig& r) { r.turnKnob(r.knob("feedback"), -40); }},
        {"Snap X", [](CardRig& r) { r.turnKnob(r.panel().knob(0), -30); }},
        {"Snap Z in 3D", [](CardRig& r) { r.turnKnob(r.panel().knob(2), -30); }},
        {"duplicate", [](CardRig& r) { r.panel().map().onDuplicateDot(0); }},
        {"insert after", [](CardRig& r) { r.panel().map().onInsertAfterDot(0); }},
        {"Snap Y", [](CardRig& r) { r.turnKnob(r.panel().knob(1), -30); }},
        {"3D", [](CardRig& r) { r.click(r.panel().depthToggle()); }},
    };
    for (const auto& [name, edit] : edits) {
        CardRig rig;
        rig.openPanel();
        if (juce::String(name).endsWith("in 3D"))
            rig.param(synth::kSnap3DParamId).setValueNotifyingHost(1.0f);
        rig.playFor(20);
        const auto before = rig.json();
        edit(rig);
        rig.playFor(20);
        const auto after = rig.json();
        EXPECT_NE(before, after) << name;
        ASSERT_TRUE(rig.undo.undo()) << name;
        rig.playFor(20);
        EXPECT_EQ(rig.json(), before) << name << ": one undo";
        EXPECT_FALSE(rig.undo.canUndo()) << name << " made more than one step";
        ASSERT_TRUE(rig.undo.redo()) << name;
        rig.playFor(20);
        EXPECT_EQ(rig.json(), after) << name << ": redo";
        EXPECT_TRUE(rig.feature().isOpen()) << name << ": an undo closed the panel";
    }
}

TEST(SnapshotsPanel, ADotClickSelectsItWithoutMovingTheRingAndSaysWhereAKnobGoes) {
    CardRig rig;
    rig.openPanel();
    auto& map = rig.panel().map();
    const auto ring = rig.snapshots().restingRing();
    rig.drag(map, map.getDotCentre(1), {});
    EXPECT_EQ(rig.snapshots().selected(), 1);
    EXPECT_EQ(rig.snapshots().restingRing(), ring);
    EXPECT_EQ(rig.panel().statusText(), "Knobs edit Wet");
    map.onDeleteDot(0);
    ASSERT_EQ(rig.names(), juce::StringArray({"Wet"}));
    EXPECT_EQ(rig.snapshots().selected(), 0) << "the selection stays on its snapshot";
}

TEST(SnapshotsPanel, AKnobEditGoesToTheSelectedSnapshotElseTheNearestWhichLights) {
    CardRig rig;
    rig.openPanel();
    const auto valueIn = [&](int snapshot) {
        const auto& params = rig.snapshots().params();
        const auto slot = std::find(params.begin(), params.end(), &rig.param("feedback")) - params.begin();
        return rig.snapshots().list()[(size_t)snapshot].values[(size_t)slot];
    };
    rig.snapshots().setSelected(1);
    float dry = valueIn(0), wet = valueIn(1);
    rig.turnKnob(rig.knob("feedback"), 40);
    EXPECT_EQ(valueIn(0), dry);
    EXPECT_NE(valueIn(1), wet);

    rig.snapshots().setSelected(-1);
    rig.param("snapX").setValueNotifyingHost(0.2f);
    rig.playFor(20);
    wet = valueIn(1);
    dry = valueIn(0);
    rig.turnKnob(rig.knob("feedback"), -40, [&] { rig.tick(); });
    EXPECT_NE(valueIn(0), dry);
    EXPECT_EQ(valueIn(1), wet);
}

TEST(SnapshotsPanel, TabWalksAddDotsRingKnobsDepthAndClose) {
    CardRig rig;
    rig.openPanel();
    auto& panel = rig.panel();
    rig.click(panel.depthToggle());
    const auto stops = panel.tabStops();
    ASSERT_GE(stops.size(), 9u);
    EXPECT_EQ(stops.front(), &panel.addButton());
    EXPECT_EQ(stops.back(), &panel.closeButton());
    const auto at = [&](const juce::Component* c) { return std::find(stops.begin(), stops.end(), c) - stops.begin(); };
    EXPECT_EQ(at(panel.map().getDotStop(0)), 1);
    EXPECT_LT(at(panel.map().getDotStop(1)), at(panel.map().getCursorStop()));
    EXPECT_LT(at(panel.map().getCursorStop()), at(&panel.knob(0)));
    EXPECT_LT(at(&panel.knob(0)), at(&panel.knob(1)));
    EXPECT_LT(at(&panel.knob(1)), at(&panel.depthToggle()));
    EXPECT_LT(at(&panel.depthToggle()), at(&panel.knob(2)));
    for (auto* stop : stops) {
        EXPECT_TRUE(stop->isVisible());
        EXPECT_TRUE(stop->getTitle().isNotEmpty()) << stop->getComponentID();
        EXPECT_TRUE(stop->getWantsKeyboardFocus()) << stop->getComponentID();
    }
    for (juce::Component* control :
         std::initializer_list<juce::Component*>{&panel.addButton(), &panel.closeButton(), &panel.depthToggle(),
                                                 &panel.knob(0), &panel.knob(1), &panel.knob(2)}) {
        auto* tip = dynamic_cast<juce::TooltipClient*>(control);
        ASSERT_NE(tip, nullptr);
        EXPECT_TRUE(tip->getTooltip().isNotEmpty()) << control->getTitle();
    }
}

TEST(SnapshotsPanel, NothingInItOverlapsAndEverythingStaysInside) {
    CardRig rig;
    rig.openPanel();
    auto& panel = rig.panel();
    rig.click(panel.depthToggle());
    const auto body = panel.getLocalBounds().reduced(synth::ui::SnapshotsPanel::kMargin);
    std::vector<juce::Component*> controls{&panel.addButton(),  &panel.closeButton(), &panel.map(),
                                           &panel.knob(0),      &panel.knob(1),       &panel.knob(2),
                                           &panel.depthToggle()};
    for (size_t i = 0; i < controls.size(); ++i) {
        EXPECT_TRUE(body.contains(controls[i]->getBounds())) << controls[i]->getTitle();
        for (size_t k = i + 1; k < controls.size(); ++k)
            EXPECT_FALSE(controls[i]->getBounds().intersects(controls[k]->getBounds()))
                << controls[i]->getTitle() << " over " << controls[k]->getTitle();
    }
}

TEST(SnapshotsPanel, ItsOwnWordsFitTheirRowWithOneSnapshotAndWithTwo) {
    CardRig rig(true);
    rig.openPanel();
    auto& panel = rig.panel();
    for (int saved = 1; saved <= 2; ++saved) {
        rig.click(panel.addButton());
        int read = 0;
        for (auto* child : panel.getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->getText().isNotEmpty()) {
                const float room = (float)label->getBorderSize().subtractedFrom(label->getLocalBounds()).getWidth();
                if (label->getText() != panel.statusText())
                    continue;
                ++read;
                EXPECT_LE(juce::GlyphArrangement::getStringWidth(label->getFont(), label->getText()), room)
                    << label->getText();
            }
        EXPECT_EQ(read, 1) << saved << " saved: " << panel.statusText();
    }
}

TEST(SnapshotsPanel, NothingUnderItShowsThroughInAnyTheme) {
    CardRig rig;
    rig.openPanel();
    auto& panel = rig.panel();
    const auto inside = panel.getLocalBounds().reduced(synth::ui::SnapshotsPanel::kMargin + 8);
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lnf;
        lnf.applyTheme(theme);
        panel.setLookAndFeel(&lnf);
        const auto over = [&panel](juce::Colour behind) {
            juce::Image image(juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
            juce::Graphics g(image);
            g.fillAll(behind);
            panel.paintEntireComponent(g, true);
            return image;
        };
        const auto white = over(juce::Colours::white), black = over(juce::Colours::black);
        int through = 0;
        for (int y = inside.getY(); y < inside.getBottom(); ++y)
            for (int x = inside.getX(); x < inside.getRight(); ++x)
                through += white.getPixelAt(x, y) != black.getPixelAt(x, y) ? 1 : 0;
        EXPECT_EQ(through, 0) << theme.name;
        panel.setLookAndFeel(nullptr);
    }
}

TEST(SnapshotsPanel, ACopiedModuleCarriesItsOwnSnapshotsAndASavedOneReopensTheSame) {
    CardRig rig;
    rig.openPanel();
    rig.panel().map().onCommitDotColour(0, std::nullopt, juce::Colours::hotpink.getARGB());
    const auto saved = rig.json();
    CardRig reopened(juce::JSON::parse(saved));
    EXPECT_EQ(reopened.json(), saved);
    reopened.openPanel();
    EXPECT_EQ(reopened.panel().map().getNumDots(), 2);

    rig.editor->selectModule(rig.node(kDelayUuid)->nodeID, false);
    rig.editor->copySelection();
    rig.editor->pasteClipboard();
    int copies = 0;
    for (auto* n : rig.engine.getGraph().getNodes())
        if (n != rig.node(kDelayUuid))
            if (const auto* s = synth::snapshotsOf(n->getProcessor()); s != nullptr && !s->isEmpty()) {
                ++copies;
                EXPECT_EQ(s->list().size(), 2u);
                EXPECT_EQ(s->list()[0].colour, rig.snapshots().list()[0].colour);
            }
    EXPECT_EQ(copies, 1);
}
