// ShownShapeCurveTests.cpp -- the one rule every morph map's curve follows, run on every host of a map
// (MorphHostRigs.h): a selected dot shows and edits its own shape wherever the ring stands; the ring selected shows the
// blend, read only.
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/PointEditing/DoubleClickSequence.h"
#include "Modules/Filter/CustomFilterBlend.h"
#include "Modules/Lfo/LfoShapeBlender.h"
#include "MorphHostRigs.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/ShapeNameLine.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorGeometry.h"
#include "UI/ModuleViews/MorphMap/MorphMapPalette.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <set>

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

void forEveryHost(const std::function<void(MorphHost&)>& check) {
    for (const auto& entry : morphHosts()) {
        SCOPED_TRACE(entry.name);
        auto host = entry.make();
        ASSERT_EQ(host->map().getNumDots(), 3);
        check(*host);
    }
}

float levelAt(const CurveModel& model, float x) {
    const auto at = model.playheadForX((double)x);
    return model.valueAt(at.segment, at.progress);
}

float curveDistance(const CurveModel& shown, const synth::LfoCustomWave& wave) {
    float worst = 0.0f;
    for (int i = 0; i < 64; ++i) {
        const float x = ((float)i + 0.5f) / 64.0f;
        worst = juce::jmax(worst, std::abs(levelAt(shown, x) - wave.evaluate(x)));
    }
    return worst;
}

/** What the module plays at the cursor, at `x`: its own table, read here without the adapter. */
std::function<float(float)> playedNow(MorphHost& host) {
    std::vector<float> table;
    if (auto* lfo = dynamic_cast<LFOModule*>(host.node->getProcessor())) {
        const auto blend = synth::LfoShapeBlender::blendedTable(lfo->getCustomShapes(), lfo->getModulatedMorphX(),
                                                                lfo->getModulatedMorphY(), lfo->getDisplayMorphZ(),
                                                                lfo->getModulatedExtra());
        table.assign(blend.begin(), blend.end());
    } else {
        auto* filter = dynamic_cast<FilterModule*>(host.node->getProcessor());
        table = synth::customfilter::blendedGridDb(filter->getCustomShapes(), filter->getModulatedMorphX(),
                                                   filter->getModulatedMorphY(), filter->getDisplayMorphZ(),
                                                   filter->getModulatedExtra());
        for (auto& db : table)
            db = juce::jlimit(0.0f, 1.0f, synth::CustomFilterShapes::dbToY(db));
    }
    return [table](float x) {
        const float at = x * (float)(table.size() - 1);
        const auto k = juce::jmin((size_t)at, table.size() - 2);
        return table[k] + (table[k + 1] - table[k]) * (at - (float)k);
    };
}

synth::LfoCustomWave shapeCurve(MorphHost& host, int index) { return host.adapter->getShapes()[(size_t)index].curve; }
synth::LfoCustomWave blendNow(MorphHost& host) { return host.adapter->blendCurve(); }

constexpr float kSame = 1.0e-3f;

} // namespace

// A view that owns a map and is not in morphHosts() fails here, so it cannot ship without the rule.
TEST_F(ModuleComponentTest, EveryMorphMapHostIsInTheShownShapeSweep) {
    auto root = juce::File::getCurrentWorkingDirectory();
    const juce::String thisTest = "Tests/UI/ModuleViews/ShapeEditor/ShownShapeCurveTests.cpp";
    while (root.getParentDirectory() != root &&
           !(root.getChildFile("Source/UI").isDirectory() && root.getChildFile(thisTest).existsAsFile()))
        root = root.getParentDirectory();
    const auto source = root.getChildFile("Source/UI");
    ASSERT_TRUE(source.isDirectory()) << source.getFullPathName();
    std::set<juce::String> listed;
    for (const auto& entry : morphHosts())
        listed.insert(entry.source);
    // Maps of something that has no curve to show.
    const std::set<juce::String> withoutACurve{"Graph/Snapshots/SnapshotsPanel.h"};
    std::set<juce::String> found;
    for (const auto& file : source.findChildFiles(juce::File::findFiles, true, "*.h;*.cpp")) {
        const auto path = file.getRelativePathFrom(source).replaceCharacter('\\', '/');
        const auto text = file.loadFileAsString();
        if (!path.startsWith("ModuleViews/MorphMap/") && withoutACurve.count(path) == 0 &&
            (text.contains("ShapeWindowMap map") || text.contains(" MorphMap map") ||
             text.contains("make_unique<MorphMap>") || text.contains("make_unique<synth::ui::MorphMap>")))
            found.insert(path);
    }
    EXPECT_EQ(found, listed) << "add the new host to morphHosts()";
}

// Regression test for FRO2700: clicking a dot on the LFO card left the curve on the shape under the ring.
TEST_F(ModuleComponentTest, ClickingADotShowsItsShapeWhereverTheRingIsAndTicksDoNotTakeItBack) {
    forEveryHost([](MorphHost& host) {
        const auto shapes = host.adapter->getShapes();
        for (const int ringOn : {0, 1, 2}) {
            host.moveRing(shapes[(size_t)ringOn].position[0], shapes[(size_t)ringOn].position[1]);
            const int dot = (ringOn + 1) % 3;
            host.clickDot(dot);
            for (int tick = 0; tick < 3; ++tick) {
                EXPECT_EQ(host.controller().shownShape(), dot);
                EXPECT_FALSE(host.curve().isReadOnly());
                EXPECT_LT(curveDistance(host.curve().getModel(), shapeCurve(host, dot)), kSame);
                host.tick();
            }
            EXPECT_TRUE(host.curve().getDescription().contains(shapes[(size_t)dot].name));
        }
    });
}

TEST_F(ModuleComponentTest, TheRingShowsTheBlendReadOnlyEvenOnADotAndFollowsIt) {
    forEveryHost([](MorphHost& host) {
        host.clickDot(1);
        host.clickRing();
        const auto shapes = host.adapter->getShapes();
        const juce::Point<float> places[] = {
            {0.4f, 0.4f}, {shapes[0].position[0], shapes[0].position[1]}, {0.6f, 0.7f}};
        for (const auto at : places) {
            host.moveRing(at.x, at.y);
            EXPECT_EQ(host.controller().shownShape(), -1);
            EXPECT_TRUE(host.curve().isReadOnly());
            EXPECT_LT(curveDistance(host.curve().getModel(), blendNow(host)), kSame);
            EXPECT_TRUE(host.curve().getDescription().contains("read only"));
            EXPECT_TRUE(host.curve().isMarkerDotAllowed()) << "the blend is what plays";
        }
        EXPECT_TRUE(host.curve().getWantsKeyboardFocus()) << "a Tab stop although nothing can be edited";
    });
}

// Regression test for FRO2700: the blend was drawn from a curve thinned to a few points picked anew at every cursor
// place, so a moving ring made the line jump (the Filter's by a quarter of its height) while the sound changed
// smoothly.
TEST_F(ModuleComponentTest, AMovingBlendAndItsDashedLineAreDrawnAsPlayedWithoutJumps) {
    forEveryHost([](MorphHost& host) {
        const bool card = host.window == nullptr;
        constexpr int kSamples = 256;
        constexpr float kPixel = 0.005f; // well under a pixel of any of these curves
        const auto sweep = [&](const char* what, const std::function<const CurveModel&()>& drawn) {
            SCOPED_TRACE(what);
            std::vector<float> lastDrawn, lastPlayed;
            float worst = 0.0f, worstJump = 0.0f;
            for (int step = 0; step <= 60; ++step) {
                host.moveRing(0.15f + 0.7f * (float)step / 60.0f, 0.3f);
                const auto played = playedNow(host);
                std::vector<float> nowDrawn, nowPlayed;
                for (int i = 0; i < kSamples; ++i) {
                    const float x = ((float)i + 0.5f) / (float)kSamples;
                    nowDrawn.push_back(levelAt(drawn(), x));
                    nowPlayed.push_back(played(x));
                    worst = juce::jmax(worst, std::abs(nowDrawn.back() - nowPlayed.back()));
                    if (step > 0)
                        worstJump = juce::jmax(worstJump, std::abs((nowDrawn.back() - lastDrawn[(size_t)i]) -
                                                                   (nowPlayed.back() - lastPlayed[(size_t)i])));
                }
                lastDrawn = nowDrawn;
                lastPlayed = nowPlayed;
            }
            EXPECT_LT(worst, kPixel);
            EXPECT_LT(worstJump, kPixel);
        };
        host.clickRing();
        sweep("the blend", [&]() -> const CurveModel& { return host.curve().getModel(); });
        if (!card)
            return;
        host.clickDot(1);
        host.morph().getBlendLineButton().setToggleState(true, juce::sendNotificationSync);
        ASSERT_TRUE(host.curve().hasReferenceLine());
        sweep("the dashed line", [&]() -> const CurveModel& { return *host.curve().getReferenceLine(); });
    });
}

TEST_F(ModuleComponentTest, TheDashedLineOfWhatPlaysIsSeenBehindTheShape) {
    for (const bool lfo : {true, false}) {
        SCOPED_TRACE(lfo ? "LFO" : "Filter");
        auto host = makeMorphHost(lfo, false);
        host->clickDot(1);
        host->moveRing(0.3f, 0.4f);
        auto& curve = host->curve();
        auto& button = host->morph().getBlendLineButton();
        const auto picture = [&] { return curve.createComponentSnapshot(curve.getLocalBounds(), false, 1.0f); };
        const auto without = picture();
        button.setToggleState(true, juce::sendNotificationSync);
        const auto with = picture();
        int changed = 0;
        for (int x = 0; x < with.getWidth(); ++x)
            for (int y = 0; y < with.getHeight(); ++y)
                if (with.getPixelAt(x, y) != without.getPixelAt(x, y)) {
                    ++changed;
                    break;
                }
        const float part = (float)changed / (float)with.getWidth();
        EXPECT_GT(part, 0.3f) << "the line is not drawn";
        EXPECT_LT(part, 0.95f) << "no gaps between the dashes";
    }
}

TEST_F(ModuleComponentTest, AnEditChangesOnlyTheShownShapeAsOneUndoStep) {
    forEveryHost([](MorphHost& host) {
        host.moveRing(0.5f, 0.5f);
        for (const int dot : {2, 0}) {
            host.clickDot(dot);
            const auto before = host.adapter->getShapes();
            const int serial = host.undo.getEditSerial();
            auto& curve = host.curve();
            curve.selectNodeRelative(1);
            ASSERT_TRUE(curve.nudgeSelectedNode(0.0, -0.11f, true) || curve.nudgeSelectedNode(0.0, 0.11f, true));
            const auto after = host.adapter->getShapes();
            for (int i = 0; i < 3; ++i)
                EXPECT_EQ(after[(size_t)i] == before[(size_t)i], i != dot) << "shape " << i;
            EXPECT_EQ(host.undo.getEditSerial(), serial + 1);
            host.undo.undo();
            host.tick();
            EXPECT_EQ(host.adapter->getShapes(), before);
            EXPECT_LT(curveDistance(host.curve().getModel(), before[(size_t)dot].curve), kSame);
        }
    });
}

TEST_F(ModuleComponentTest, EveryEditOfTheBlendIsRefusedWithTheHint) {
    forEveryHost([](MorphHost& host) {
        host.clickRing();
        host.moveRing(0.5f, 0.5f);
        const auto before = host.adapter->getShapes();
        const int serial = host.undo.getEditSerial();
        auto& curve = host.curve();
        const FadeAnimateGuard noWait(AnimationMode::off);
        const auto refused = [&](const char* what) {
            EXPECT_FLOAT_EQ(curve.getReadOnlyHintAlpha(), 1.0f) << what;
            EXPECT_EQ(host.adapter->getShapes(), before) << what;
            EXPECT_EQ(host.undo.getEditSerial(), serial) << what;
        };
        const auto centre = curve.getLocalBounds().toFloat().getCentre();
        curve.mouseDown(curveLeftClick(curve, centre));
        curve.mouseDrag(curveLeftDrag(curve, centre + juce::Point<float>(20.0f, 20.0f), centre));
        curve.mouseUp(curveLeftDrag(curve, centre + juce::Point<float>(20.0f, 20.0f), centre));
        refused("a drag");
        if (host.window != nullptr) { // on the card a double-click opens the window, which needs a display
            synth::ui::test::sendDoubleClick(curve, centre);
            refused("a double-click");
        }
        // Used up here: a Delete that went on would remove the module.
        EXPECT_TRUE(curve.keyPressed(key(juce::KeyPress::deleteKey)));
        refused("Delete");
        EXPECT_TRUE(curve.keyPressed(key(juce::KeyPress::upKey)));
        refused("an arrow");
        // What only a curve with corners has (the LFO's window): a point's menu, corner or smooth, a typed place.
        EXPECT_FALSE(curve.setSelectedSmooth(true));
        curve.typePointPosition();
        EXPECT_EQ(curve.findChildWithID("pointValueField"), nullptr);
        EXPECT_TRUE(curve.showPointMenuForKeyboard()) << "used up, with the hint";
        refused("a corner edit");
        EXPECT_TRUE(curve.getDrawnDotsForTest().empty()) << "no points on the blend";
    });
}

TEST_F(ModuleComponentTest, AddingDuplicatingAndUndoingKeepTheCurveAndTheSelectionTogether) {
    forEveryHost([](MorphHost& host) {
        host.clickRing();
        const int added = host.controller().addShapeInFreeSpot();
        ASSERT_EQ(added, 3);
        EXPECT_EQ(host.controller().shownShape(), 3) << "a new shape is shown at once";
        EXPECT_FALSE(host.curve().isReadOnly());
        host.undo.undo();
        host.tick();
        EXPECT_EQ(host.controller().shownShape(), -1) << "it is gone again: the ring";
        EXPECT_TRUE(host.curve().isReadOnly());

        host.clickDot(0);
        const int copy = host.controller().duplicateShape(0);
        EXPECT_EQ(host.controller().shownShape(), copy);
        host.clickDot(3); // the shape that was third
        const auto kept = shapeCurve(host, 3);
        host.controller().deleteShape(copy);
        EXPECT_EQ(host.controller().shownShape(), 2) << "the same shape, one place earlier";
        EXPECT_LT(curveDistance(host.curve().getModel(), kept), kSame);
    });
}

TEST_F(ModuleComponentTest, DeletingTheShownShapeShowsTheBlendAndUndoBringsTheChoiceBack) {
    forEveryHost([](MorphHost& host) {
        host.clickDot(2);
        ASSERT_TRUE(host.controller().deleteShape(2));
        EXPECT_EQ(host.controller().shownShape(), -1);
        EXPECT_TRUE(host.curve().isReadOnly());
        host.undo.undo();
        host.tick();
        EXPECT_EQ(host.controller().shownShape(), 2);
        EXPECT_FALSE(host.curve().isReadOnly());
        EXPECT_LT(curveDistance(host.curve().getModel(), shapeCurve(host, 2)), kSame);
    });
}

TEST_F(ModuleComponentTest, OneShapeIsShownAndEditableWithNothingSelected) {
    forEveryHost([](MorphHost& host) {
        host.controller().deleteShape(2);
        host.controller().deleteShape(1);
        host.clickRing();
        host.tick();
        EXPECT_EQ(host.controller().shownShape(), 0);
        EXPECT_FALSE(host.curve().isReadOnly());
        EXPECT_TRUE(host.curve().isMarkerDotAllowed());
        EXPECT_LT(curveDistance(host.curve().getModel(), shapeCurve(host, 0)), kSame);
    });
}

TEST_F(ModuleComponentTest, TheMarkerDotNeedsTheRingOnTheShownShapeInTwoAndThreeDimensions) {
    forEveryHost([](MorphHost& host) {
        const auto shapes = host.adapter->getShapes();
        const auto ringOnOne = [&] { host.moveRing(shapes[1].position[0], shapes[1].position[1]); };
        host.clickDot(1);
        ringOnOne();
        EXPECT_TRUE(host.curve().isMarkerDotAllowed());
        host.moveRing(0.5f, 0.5f);
        EXPECT_FALSE(host.curve().isMarkerDotAllowed()) << "another curve is playing";

        host.setParam("morph3d", 1.0f);
        host.setParam("morphZ", 0.5f);
        ringOnOne();
        EXPECT_TRUE(host.curve().isMarkerDotAllowed()) << "on the dot, at its depth";
        host.setParam("morphZ", 1.0f);
        host.tick();
        EXPECT_FALSE(host.curve().isMarkerDotAllowed()) << "over the dot, but far from it in depth";
    });
}

TEST_F(ModuleComponentTest, TheCurveWearsTheShownShapesColour) {
    forEveryHost([](MorphHost& host) {
        const FadeAnimateGuard noWait(AnimationMode::off);
        const auto& colors = synth::theme::themeOf(host.curve()).colors;
        for (const int dot : {0, 2}) {
            host.clickDot(dot);
            const auto shape = host.adapter->getShapes()[(size_t)dot];
            EXPECT_EQ(host.curve().getDrawnCurveColour(),
                      morphShapeColour(colors, morphColourSlot(shape.colourIndex, dot), shape.colour));
        }
    });
}

// The curve and the card's name line show the dot's colour too.
TEST_F(ModuleComponentTest, APickedDotColourEasesOnTheCurveAndADraggedOneLandsAtOnce) {
    forEveryHost([](MorphHost& host) {
        host.clickDot(0);
        auto& curve = host.curve();
        curve.forceShownGlideForTest(true);
        curve.stepShownGlideForTest(1000.0);
        RestoredColourGlide::setAnimateOffScreenForTest(true);
        auto* nameLine = host.window == nullptr ? &host.morph().getNameLine() : nullptr;
        const auto set = [&host](ColourPick::Kind kind, juce::Colour colour) {
            const ColourPick scope(kind);
            host.map().onPreviewDotColour(0, colour);
            host.tick();
        };
        const auto before = curve.getDrawnCurveColour();

        set(ColourPick::Kind::Pick, juce::Colour(0xff0000ff));
        EXPECT_EQ(curve.getDrawnCurveColour(), before) << "the first frame is still the old colour";
        curve.stepShownGlideForTest(40.0);
        EXPECT_NE(curve.getDrawnCurveColour(), before);
        EXPECT_NE(curve.getDrawnCurveColour(), juce::Colour(0xff0000ff));
        if (nameLine != nullptr) {
            nameLine->stepColourGlideForTest(40.0);
            EXPECT_NE(nameLine->getDrawnColourForTest(), juce::Colour(0xff0000ff));
        }

        set(ColourPick::Kind::Drag, juce::Colour(0xff00ff00));
        EXPECT_EQ(curve.getDrawnCurveColour(), juce::Colour(0xff00ff00));
        if (nameLine != nullptr)
            EXPECT_EQ(nameLine->getDrawnColourForTest(), juce::Colour(0xff00ff00));
        RestoredColourGlide::setAnimateOffScreenForTest(false);
    });
}

TEST_F(ModuleComponentTest, UndoingADotColourEasesTheCardsNameLineBack) {
    forEveryHost([](MorphHost& host) {
        if (host.window != nullptr)
            return; // the line is the card's
        host.clickDot(0);
        auto& line = host.morph().getNameLine();
        RestoredColourGlide::setAnimateOffScreenForTest(true);
        const auto before = line.getDrawnColourForTest();
        const juce::Colour blue(0xff0000ff);
        host.map().onCommitDotColour(0, std::nullopt, blue.getARGB());
        host.tick();
        line.stepColourGlideForTest(1000.0);
        ASSERT_EQ(line.getDrawnColourForTest(), blue);

        ASSERT_TRUE(host.undo.undo());
        host.tick();
        EXPECT_EQ(line.getDrawnColourForTest(), blue) << "the first frame is still the undone colour";
        line.stepColourGlideForTest(40.0);
        EXPECT_NE(line.getDrawnColourForTest(), blue);
        EXPECT_NE(line.getDrawnColourForTest(), before);
        line.stepColourGlideForTest(1000.0);
        EXPECT_EQ(line.getDrawnColourForTest(), before);
        RestoredColourGlide::setAnimateOffScreenForTest(false);
    });
}

TEST_F(ModuleComponentTest, GoingToAnotherShapeGlidesTheLineAndTheColour) {
    forEveryHost([](MorphHost& host) {
        host.clickDot(0);
        auto& curve = host.curve();
        curve.forceShownGlideForTest(true);
        const auto lineBefore = curve.getDrawnCurvePointsForTest();
        const auto colourBefore = curve.getDrawnCurveColour();
        host.clickDot(1);
        curve.stepShownGlideForTest(0.0);
        const auto first = curve.getDrawnCurvePointsForTest();
        ASSERT_FALSE(first.empty());
        EXPECT_NEAR(first.front().y, lineBefore.front().y, 1.0f) << "the first frame is where the old line was";
        EXPECT_EQ(curve.getDrawnCurveColour(), colourBefore);
        host.tick(); // the poll that follows must not cut the glide short
        curve.stepShownGlideForTest(60.0);
        const auto midColour = curve.getDrawnCurveColour();
        EXPECT_NE(midColour, colourBefore);
        curve.stepShownGlideForTest(400.0);
        EXPECT_NE(curve.getDrawnCurveColour(), midColour);
        EXPECT_LT(curveDistance(curve.getModel(), shapeCurve(host, 1)), kSame);
    });
}

// The LFO's blend is the table the sound plays, at the cursor the sound uses: modulation included, and depth in 3D.
TEST_F(ModuleComponentTest, TheLfoBlendIsTheTableThatPlaysWithTheModulatedCursorInTwoAndThreeDimensions) {
    for (const bool window : {false, true})
        for (const bool deep : {false, true}) {
            SCOPED_TRACE(juce::String(window ? "window" : "card") + (deep ? " 3D" : " 2D"));
            auto host = makeMorphHost(true, window);
            auto* lfo = dynamic_cast<LFOModule*>(host->node->getProcessor());
            if (deep) {
                auto list = lfo->getCustomShapes();
                for (size_t i = 0; i < list.shapes.size(); ++i)
                    list.shapes[i].position = {list.shapes[i].position[0], list.shapes[i].position[1], 0.3f * (float)i};
                lfo->setCustomShapes(list);
                host->setParam("morph3d", 1.0f);
                host->setParam("morphZ", 0.8f);
            }
            host->moveRing(0.3f, 0.3f);
            constexpr int kBlock = 64;
            lfo->prepareToPlay(48000.0, kBlock);
            juce::AudioBuffer<float> buffer(lfo->getTotalNumInputChannels(), kBlock);
            buffer.clear();
            for (int i = 0; i < kBlock; ++i)
                buffer.setSample(LFOModule::kMorphXChannel, i, 0.4f);
            juce::MidiBuffer midi;
            lfo->processBlock(buffer, midi);
            ASSERT_GT(lfo->getModulatedMorphX(), lfo->getCurrentMorphX() + 0.2f);
            host->tick();
            const auto table = synth::LfoShapeBlender::blendedTable(lfo->getCustomShapes(), lfo->getModulatedMorphX(),
                                                                    lfo->getModulatedMorphY(), lfo->getDisplayMorphZ(),
                                                                    lfo->getModulatedExtra());
            for (int i = 0; i < 64; ++i)
                EXPECT_NEAR(levelAt(host->curve().getModel(), (float)(i * 16) / 1024.0f), table[(size_t)(i * 16)],
                            1.0e-3f);
        }
}
