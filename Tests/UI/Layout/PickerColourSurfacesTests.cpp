// PickerColourSurfacesTests.cpp -- the guard behind "a picked colour glides, a dragged one does not": it walks
// PickerColourSurfaces.h's one list, so a surface that jumps to a picked colour, or trails a drag, fails here by name,
// and a colour picker nobody registered fails the source scan. Below it, which of the picker's own gestures is which.
#include "../../TestWait.h"
#include "../SourceScan.h"
#include "PickerColourSurfaces.h"
#include "UI/Chrome/ColourPickerFields.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <algorithm>
#include <array>
#include <gtest/gtest.h>

using namespace picker_colour_test;
using synth::ui::ColourPick;
using synth::ui::ColourPickerPopup;

namespace picker_colour_test {

OffScreenEases::OffScreenEases() {
    synth::ui::RestoredColourGlide::setAnimateOffScreenForTest(true);
    synth::ui::MorphMap::setAnimateOffScreenForTest(true);
}
OffScreenEases::~OffScreenEases() {
    synth::ui::RestoredColourGlide::setAnimateOffScreenForTest(false);
    synth::ui::MorphMap::setAnimateOffScreenForTest(false);
}

const std::vector<Entry>& pickerUsers() {
    static const std::vector<Entry> list = [] {
        std::vector<Entry> all;
        appendAppUsers(all);
        appendTimelineUsers(all);
        appendGraphUsers(all);
        appendShapeUsers(all);
        appendDrumPadUsers(all);
        return all;
    }();
    return list;
}

const std::map<std::string, Site>& pickerSites() {
    static const std::map<std::string, Site> sites{
        {"Source/UI/Timeline/TrackColourPicker.cpp", {2, "Several tracks"}},
        {"Source/UI/Timeline/TrackChannelLinkController.cpp", {1, "Track with its channel macro"}},
        {"Source/UI/Timeline/TimelineRulerComponent.cpp", {1, "Ruler marker"}},
        {"Source/UI/Timeline/TimelineSectionStrip/TimelineSectionStripMenu.cpp", {1, "Section"}},
        {"Source/UI/Graph/GraphEditor/GraphEditorMacroPrompts.cpp", {1, "Open macro"}},
        {"Source/UI/Macros/MacroPortConfigDialog/MacroPortConfigDialogInternal.h", {1, "Macro port, docked"}},
        {"Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.cpp", {1, "Several drum pads"}},
        {"Source/UI/ModuleViews/MorphMap/MorphMapKeyboard.cpp", {1, "Morph map dot"}},
        // The second one is a meter colour stop: the meters and the stops editor draw a stored gradient, no tween.
        {"Source/UI/Settings/AppearanceSettingsTab.cpp", {2, "Note colour in Settings"}},
        // These two open a picker that DrumPadColour.cpp built.
        {"Source/UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSection.cpp", {1, "Several drum pads"}},
        {"Source/UI/DrumMachine/DrumMachineKit.cpp", {1, "Several drum pads"}},
    };
    return sites;
}

} // namespace picker_colour_test

namespace {

struct FullMotion {
    FullMotion() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
        synth::ui::setReducedMotionForTest(false);
    }
    ~FullMotion() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
};

using Channels = std::array<int, 4>;
Channels channels(juce::Colour c) { return {c.getRed(), c.getGreen(), c.getBlue(), c.getAlpha()}; }

/** How far `c` is from `from` toward `to`, on the channel in which those two differ most. */
double fraction(juce::Colour c, juce::Colour from, juce::Colour to) {
    const auto a = channels(from), b = channels(to), v = channels(c);
    size_t widest = 0;
    for (size_t i = 1; i < 4; ++i)
        if (std::abs(b[i] - a[i]) > std::abs(b[widest] - a[widest]))
            widest = i;
    return b[widest] == a[widest] ? 1.0 : (double)(v[widest] - a[widest]) / (b[widest] - a[widest]);
}

int distance(juce::Colour a, juce::Colour b) {
    const auto x = channels(a), y = channels(b);
    int most = 0;
    for (size_t i = 0; i < 4; ++i)
        most = std::max(most, std::abs(x[i] - y[i]));
    return most;
}

/** A picker user with its picker open, driven by one favourite far from every colour it shows. */
class Session {
public:
    explicit Session(const Entry& entry)
        : user(entry.make())
        , popup_(user->openPicker()) {
        start = drawn();
        int best = -1;
        for (int i = 0; popup_ != nullptr && i < picker().getFavouriteCountForTest(); ++i) {
            int nearest = 255;
            for (const auto c : start)
                nearest = std::min(nearest, distance(c, picker().getFavouriteColourForTest(i)));
            if (nearest > best) {
                best = nearest;
                favourite_ = i;
            }
        }
    }
    bool ready() const { return popup_ != nullptr && !start.empty() && favourite_ >= 0; }
    ColourPickerPopup& picker() { return *dynamic_cast<ColourPickerPopup*>(popup_.get()); }
    void pickFavourite() {
        picker().clickFavouriteForTest(favourite_);
        user->refresh();
    }
    void dragTo(juce::Colour c) {
        picker().setCurrentColourForTest(c);
        user->refresh();
    }
    void commit() {
        picker().commitForTest();
        user->refresh();
    }
    void escapeAndClose() {
        picker().onPopoverCancel();
        user->refresh();
    }
    void close() {
        popup_.reset();
        user->refresh();
    }
    std::vector<juce::Colour> drawn() {
        std::vector<juce::Colour> out;
        for (const auto& place : user->shown())
            out.push_back(place.drawn());
        return out;
    }
    std::vector<juce::Colour> drawnAt(double ms) {
        for (const auto& place : user->shown())
            place.step(ms);
        return drawn();
    }

    std::unique_ptr<PickerUser> user;
    std::vector<juce::Colour> start;

private:
    std::unique_ptr<juce::Component> popup_; // after user: closing it commits through the user
    int favourite_ = -1;
};

const juce::Colour kDragged(0xffe8e010);

/** Runs `check(session, name of place i)` for every registered user. */
template <typename Check>
void forEveryUser(Check check) {
    const FullMotion motion;
    for (const auto& entry : pickerUsers()) {
        SCOPED_TRACE(entry.name);
        Session s(entry);
        if (!s.ready()) {
            ADD_FAILURE() << "its picker opens and it shows a colour";
            continue;
        }
        std::vector<std::string> names;
        for (const auto& place : s.user->shown())
            names.push_back(place.name);
        check(s, names);
    }
}

void expectSame(const std::vector<juce::Colour>& now, const std::vector<juce::Colour>& wanted,
                const std::vector<std::string>& names, const char* what) {
    for (size_t i = 0; i < names.size(); ++i)
        EXPECT_LE(distance(now[i], wanted[i]), 1) << names[i] << ": " << what << " (drawn " << now[i].toString()
                                                  << ", wanted " << wanted[i].toString() << ")";
}

/** Every place is strictly between `from` and `to`. */
void expectOnTheWay(const std::vector<juce::Colour>& mid, const std::vector<juce::Colour>& from,
                    const std::vector<juce::Colour>& to, const std::vector<std::string>& names) {
    for (size_t i = 0; i < names.size(); ++i) {
        EXPECT_GT(distance(from[i], to[i]), 24) << names[i] << ": the colour changed";
        const double f = fraction(mid[i], from[i], to[i]);
        EXPECT_GT(f, 0.02) << names[i] << ": it has left the old colour";
        EXPECT_LT(f, 0.98) << names[i] << ": it has not jumped to the new one";
    }
}

} // namespace

TEST(PickerColourSurfaces, APickedColourEasesInEveryPlaceThatShowsIt) {
    forEveryUser([](Session& s, const std::vector<std::string>& names) {
        s.pickFavourite();
        expectSame(s.drawn(), s.start, names, "the first frame is still the old colour");
        const auto mid = s.drawnAt(40.0);
        const auto end = s.drawnAt(1000.0);
        expectOnTheWay(mid, s.start, end, names);
        // With several things selected each eases from its own colour, not from the first one's.
        for (size_t a = 0; a < names.size(); ++a)
            for (size_t b = a + 1; b < names.size(); ++b)
                if (distance(s.start[a], s.start[b]) > 60 && end[a] == end[b])
                    EXPECT_GT(distance(mid[a], mid[b]), 8) << names[a] << " and " << names[b];
    });
}

TEST(PickerColourSurfaces, ADraggedColourLandsAtOnceEvenOverARunningEase) {
    forEveryUser([](Session& s, const std::vector<std::string>& names) {
        s.pickFavourite();
        s.drawnAt(40.0);
        s.dragTo(kDragged);
        const auto now = s.drawn();
        const auto end = s.drawnAt(1000.0);
        expectSame(now, end, names, "the drag's colour shows in the same frame");
        for (size_t i = 0; i < names.size(); ++i)
            EXPECT_GT(distance(end[i], s.start[i]), 24) << names[i] << ": the drag changed the colour";

        s.commit();
        expectSame(s.drawn(), end, names, "closing the picker does not flash the old colour");
        expectSame(s.drawnAt(40.0), end, names, "nor does a later frame");
    });
}

TEST(PickerColourSurfaces, ClosingThePickerMidEaseLetsItRunOn) {
    forEveryUser([](Session& s, const std::vector<std::string>& names) {
        s.pickFavourite();
        const auto mid = s.drawnAt(40.0);
        s.commit();
        expectSame(s.drawn(), mid, names, "no jump at the close");
        const auto end = s.drawnAt(1000.0);
        expectOnTheWay(mid, s.start, end, names);
        s.close();
        expectSame(s.drawnAt(1000.0), end, names, "it stays at the picked colour");
    });
}

TEST(PickerColourSurfaces, EscapeEasesBack) {
    forEveryUser([](Session& s, const std::vector<std::string>& names) {
        s.pickFavourite();
        const auto picked = s.drawnAt(1000.0);
        s.escapeAndClose();
        expectOnTheWay(s.drawnAt(40.0), picked, s.start, names);
        s.close();
        expectSame(s.drawnAt(1000.0), s.start, names, "the old colour is back");
    });
}

TEST(PickerColourSurfaces, UnderReduceMotionAPickedColourLandsAtOnce) {
    forEveryUser([](Session& s, const std::vector<std::string>& names) {
        synth::ui::setReducedMotionForTest(true);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
        s.pickFavourite();
        const auto now = s.drawn();
        expectSame(now, s.drawnAt(1000.0), names, "no ease");
        for (size_t i = 0; i < names.size(); ++i)
            EXPECT_GT(distance(now[i], s.start[i]), 24) << names[i] << ": the colour changed";
        synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
        synth::ui::setReducedMotionForTest(false);
    });
}

TEST(PickerColourSurfaces, EveryPickerInTheSourceIsRegistered) {
    using namespace synth::test::source_scan;
    static const std::regex builds(
        R"((?:make_unique<\s*(?:synth::ui::)?ColourPickerPopup\s*>|new\s+(?:synth::ui::)?ColourPickerPopup)\s*\(|ColourPickerPopup::show\s*\()");
    std::map<std::string, int> registered;
    std::set<std::string> names;
    for (const auto& entry : pickerUsers())
        names.insert(entry.name);
    for (const auto& [file, site] : pickerSites()) {
        registered[file] = site.count;
        EXPECT_TRUE(names.count(site.coveredBy)) << file << " names no entry: " << site.coveredBy;
    }
    // The popup's own files hold show() itself.
    expectCountsMatch("ColourPickerPopup",
                      countCallSites(builds, "Source/UI/Chrome/ColourPicker", {"ColourPickerPopup"}), registered,
                      "pickerSites() and pickerUsers() (Tests/UI/Layout/PickerColourSurfaces.h)");
}

// ---- Which gesture is a pick and which a drag -------------------------------------------------

namespace {

struct Gestures {
    Gestures() {
        popup.setSize(280, 312);
        for (int i = 0; i < 3; ++i)
            synth::test::flushMessageQueue();
        previews.clear();
    }
    juce::Slider* slider() {
        for (auto* child : popup.getChildren())
            for (auto* inner : child->getChildren())
                if (auto* s = dynamic_cast<juce::Slider*>(inner))
                    return s;
        return nullptr;
    }
    static juce::MouseEvent at(juce::Component& c, juce::Point<float> pos, juce::Point<float> down, bool dragged) {
        const auto now = juce::Time::getCurrentTime();
        return {juce::Desktop::getInstance().getMainMouseSource(),
                pos,
                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                0.0f,
                0.0f,
                0.0f,
                0.0f,
                0.0f,
                &c,
                &c,
                now,
                down,
                now,
                1,
                dragged};
    }
    struct Preview {
        juce::Colour colour;
        bool eases;
    };
    std::vector<Preview> previews;
    ColourPickerPopup popup{
        juce::Colours::red, nullptr, [this](juce::Colour c) { previews.push_back({c, ColourPick::isPicking()}); }, {}};
};

} // namespace

TEST(ColourPickGestures, AKeyATypedValueAndAFavouriteArePicks) {
    Gestures g;
    auto* field = g.popup.findChildWithID("colourPickerSaturationBrightness");
    ASSERT_NE(field, nullptr);
    field->keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    ASSERT_EQ(g.previews.size(), 1u);
    EXPECT_TRUE(g.previews.back().eases) << "an arrow key";

    g.popup.simulateUnbroadcastSelectorEditForTest(juce::Colours::blue); // what a typed value does to the selector
    synth::test::flushMessageQueue();
    ASSERT_EQ(g.previews.size(), 2u);
    EXPECT_EQ(g.previews.back().colour, juce::Colours::blue);
    EXPECT_TRUE(g.previews.back().eases) << "a typed value";

    g.popup.clickFavouriteForTest(0);
    ASSERT_EQ(g.previews.size(), 3u);
    EXPECT_TRUE(g.previews.back().eases) << "a favourite";

    g.popup.onPopoverCancel();
    EXPECT_EQ(g.previews.back().colour, juce::Colours::red);
    EXPECT_TRUE(g.previews.back().eases) << "Escape";
}

TEST(ColourPickGestures, APressInTheSquareIsAPickAndADragFromItIsDirect) {
    for (const char* id : {"colourPickerSaturationBrightness", "colourPickerHue"}) {
        SCOPED_TRACE(id);
        Gestures g;
        auto* field = g.popup.findChildWithID(id);
        ASSERT_NE(field, nullptr);
        const auto down = field->getLocalBounds().toFloat().getCentre();
        const auto to = down.translated(-6.0f, 30.0f);
        field->mouseDown(Gestures::at(*field, down, down, false));
        ASSERT_FALSE(g.previews.empty());
        EXPECT_TRUE(g.previews.back().eases) << "the press jumps to a colour far away";
        const auto pressed = g.previews.size();
        field->mouseDrag(Gestures::at(*field, to, down, true));
        ASSERT_GT(g.previews.size(), pressed);
        EXPECT_FALSE(g.previews.back().eases) << "the drag follows the pointer";
        EXPECT_NE(g.previews.back().colour, g.previews[pressed - 1].colour);
    }
}

TEST(ColourPickGestures, DraggingASliderIsDirectAndItsLateChangeMessageSaysNothingNew) {
    Gestures g;
    auto* slider = g.slider();
    ASSERT_NE(slider, nullptr);
    // A slider's drag arrives as its value change followed by the event its listeners get.
    const auto down = slider->getLocalBounds().toFloat().getCentre();
    slider->setValue(slider->getValue() - 60.0, juce::sendNotificationSync);
    g.popup.sliderListenerForTest().mouseDrag(Gestures::at(*slider, down.translated(-30.0f, 0.0f), down, true));
    ASSERT_EQ(g.previews.size(), 1u) << "in the same call, before the selector's own message";
    EXPECT_FALSE(g.previews.back().eases);
    for (int i = 0; i < 3; ++i)
        synth::test::flushMessageQueue();
    EXPECT_EQ(g.previews.size(), 1u) << "the late message does not start an ease";
}
