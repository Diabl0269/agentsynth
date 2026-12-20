// synth::midi vendor controller templates (Source/MidiRemote/ControllerTemplates.cpp): the
// real-hardware templates (Korg nanoKONTROL2, Arturia MiniLab 3) shipped alongside the generic
// ones, their vendor/source metadata, the Templates-menu vendor grouping, and layout-cell safety
// (no two controls sharing a physical position). Headless -- no ControllerProfileStore, no file I/O
// (templates come from BinaryData).

#include "MidiRemote/ControllerTemplates.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <utility>

using namespace synth;
using namespace synth::midi;

namespace {

const std::vector<juce::String> kVendorTemplateIds = {
    "template-korg-nanokontrol2",
    "template-arturia-minilab-3",
    "template-novation-launch-control-xl-3",
    "template-arturia-beatstep",
};

} // namespace

TEST(ControllerTemplatesVendorTest, EveryVendorTemplateHasANonEmptySourceCitation) {
    for (const auto& info : listControllerTemplates()) {
        if (info.vendor.isEmpty())
            continue;
        EXPECT_FALSE(info.source.isEmpty()) << info.id.toStdString();
        // A citation names at least the document it came from -- catches an accidental
        // placeholder/empty-ish string slipping through.
        EXPECT_GT(info.source.length(), 20) << info.id.toStdString();
    }
}

TEST(ControllerTemplatesVendorTest, EveryVendorTemplateLoadsWithNoOverlappingLayoutCells) {
    for (const auto& id : kVendorTemplateIds) {
        ControllerProfile p;
        ASSERT_TRUE(loadControllerTemplate(id, p)) << id.toStdString();
        std::set<std::pair<int, int>> cells;
        for (const auto& c : p.controls) {
            const auto cell = std::make_pair(c.layout.col, c.layout.row);
            EXPECT_TRUE(cells.insert(cell).second)
                << id.toStdString() << " control " << c.id.toStdString() << " overlaps another at col=" << cell.first
                << " row=" << cell.second;
        }
    }
}

TEST(ControllerTemplatesVendorTest, KorgNanoKontrol2HasTheDocumentedSurface) {
    ControllerProfile p;
    ASSERT_TRUE(loadControllerTemplate("template-korg-nanokontrol2", p));
    EXPECT_EQ(p.controls.size(), 51u);
    int knobs = 0, faders = 0, buttons = 0;
    for (const auto& c : p.controls) {
        switch (c.kind) {
        case ControlKind::knob:
            ++knobs;
            break;
        case ControlKind::fader:
            ++faders;
            break;
        case ControlKind::button:
            ++buttons;
            break;
        default:
            ADD_FAILURE() << "unexpected kind for " << c.id.toStdString();
        }
        // Every control's channel is documented as "any" (see the template's own "source"): the
        // manual's Native-KORG-mode table gives no factory Global/Group MIDI Channel value.
        EXPECT_EQ(c.message.channel, 0);
        EXPECT_EQ(c.message.type, MessageType::cc);
    }
    EXPECT_EQ(knobs, 8);
    EXPECT_EQ(faders, 8); // sliders map onto Control::kind == fader (no separate "slider" kind)
    EXPECT_EQ(buttons, 51 - 16);
}

TEST(ControllerTemplatesVendorTest, ArturiaMiniLab3HasTheDocumentedSurface) {
    ControllerProfile p;
    ASSERT_TRUE(loadControllerTemplate("template-arturia-minilab-3", p));
    EXPECT_EQ(p.controls.size(), 20u);
    int encoders = 0, faders = 0, pads = 0;
    for (const auto& c : p.controls) {
        switch (c.kind) {
        case ControlKind::encoder:
            ++encoders;
            EXPECT_EQ(c.message.type, MessageType::cc);
            EXPECT_EQ(c.message.channel, 0); // not documented for the fixed ARTURIA-mode mapping
            break;
        case ControlKind::fader:
            ++faders;
            EXPECT_EQ(c.message.type, MessageType::cc);
            EXPECT_EQ(c.message.channel, 0);
            break;
        case ControlKind::pad:
            ++pads;
            EXPECT_EQ(c.message.type, MessageType::note);
            EXPECT_EQ(c.message.channel, 10); // documented: pads always transmit on channel 10
            break;
        default:
            ADD_FAILURE() << "unexpected kind for " << c.id.toStdString();
        }
    }
    EXPECT_EQ(encoders, 8);
    EXPECT_EQ(faders, 4);
    EXPECT_EQ(pads, 8);
}

TEST(ControllerTemplatesVendorTest, NovationLaunchControlXL3HasTheDocumentedSurface) {
    ControllerProfile p;
    ASSERT_TRUE(loadControllerTemplate("template-novation-launch-control-xl-3", p));
    // 48 surface controls + Play/Record + Page/Track pairs + the two row toggles.
    EXPECT_EQ(p.controls.size(), 56u);
    int encoders = 0, faders = 0, buttons = 0;
    for (const auto& c : p.controls) {
        switch (c.kind) {
        case ControlKind::encoder:
            ++encoders;
            EXPECT_EQ(c.message.type, MessageType::cc);
            EXPECT_EQ(c.message.channel, 16);
            break;
        case ControlKind::fader:
            ++faders;
            EXPECT_EQ(c.message.type, MessageType::cc);
            EXPECT_EQ(c.message.channel, 16);
            break;
        case ControlKind::button:
            ++buttons;
            EXPECT_EQ(c.message.type, MessageType::cc);
            // Regression test for FRO2957: in DAW mode every button is on channel 1 (guide p.9); only
            // encoders and faders are on 16. The template once put the button rows on 16 and heard nothing.
            EXPECT_EQ(c.message.channel, 1) << c.id.toStdString();
            break;
        default:
            ADD_FAILURE() << "unexpected kind for " << c.id.toStdString();
        }
    }
    EXPECT_EQ(encoders, 24);
    EXPECT_EQ(faders, 8);
    EXPECT_EQ(buttons, 24);
    // Verify specific CC numbers
    auto findControl = [&p](const juce::String& id) -> const Control* {
        for (const auto& c : p.controls)
            if (c.id == id)
                return &c;
        return nullptr;
    };
    const auto* enc1 = findControl("enc1");
    ASSERT_NE(enc1, nullptr);
    EXPECT_EQ(enc1->message.number, 13);
    const auto* fader8 = findControl("fader8");
    ASSERT_NE(fader8, nullptr);
    EXPECT_EQ(fader8->message.number, 12);
    const auto* btnBottom8 = findControl("btnBottom8");
    ASSERT_NE(btnBottom8, nullptr);
    EXPECT_EQ(btnBottom8->message.number, 52);

    for (const auto& [id, number] : std::vector<std::pair<const char*, int>>{{"btnTop1", 37},
                                                                             {"btnTop8", 44},
                                                                             {"btnBottom1", 45},
                                                                             {"pageUp", 106},
                                                                             {"pageDown", 107},
                                                                             {"trackLeft", 103},
                                                                             {"trackRight", 102},
                                                                             {"soloArmToggle", 65},
                                                                             {"muteSelectToggle", 66}}) {
        const auto* c = findControl(id);
        ASSERT_NE(c, nullptr) << id;
        EXPECT_EQ(c->message.number, number) << id;
        EXPECT_EQ(c->message.channel, 1) << id;
    }

    // The DAW-mode enable/disable SysEx, and the two new transport controls with their actions[]
    // bindings -- same "loads verbatim, applyControllerTemplate re-points the placeholder ids"
    // shape as BeatStep's Play/Stop above (see
    // docs/control/midi-remote-device-handshake.md#device-handshake).
    EXPECT_FALSE(p.handshake.isEmpty());
    const std::vector<std::uint8_t> expectedOpen = {0xF0, 0x00, 0x20, 0x29, 0x02, 0x15, 0x02, 0x7F, 0xF7};
    const std::vector<std::uint8_t> expectedClose = {0xF0, 0x00, 0x20, 0x29, 0x02, 0x15, 0x02, 0x00, 0xF7};
    EXPECT_EQ(p.handshake.openMessage, expectedOpen);
    EXPECT_EQ(p.handshake.closeMessage, expectedClose);
    // The device's ports are named asymmetrically, so this hint is what lets
    // resolveHandshakeOutput() (and the Add-controller popover's preselect) find the "DAW" port
    // even when a profile's `input` still names the wrong sibling one.
    EXPECT_EQ(p.handshake.port, "DAW");

    const auto* play = findControl("play");
    ASSERT_NE(play, nullptr);
    EXPECT_EQ(play->message.channel, 1);
    EXPECT_EQ(play->message.number, 116);
    const auto* record = findControl("record");
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->message.channel, 1);
    EXPECT_EQ(record->message.number, 118);

    ASSERT_EQ(p.actions.size(), 2u);
    auto findAction = [&p](const juce::String& actionId) -> const Assignment* {
        for (const auto& a : p.actions)
            if (a.target.isAction() && a.target.action.actionId == actionId)
                return &a;
        return nullptr;
    };
    const auto* playAction = findAction("transportTogglePlayStop");
    ASSERT_NE(playAction, nullptr);
    EXPECT_EQ(playAction->spec, play->message);
    const auto* recordAction = findAction("transportRecord");
    ASSERT_NE(recordAction, nullptr);
    EXPECT_EQ(recordAction->spec, record->message);
}

TEST(ControllerTemplatesVendorTest, ArturiaBeatStepHasTheDocumentedSurface) {
    ControllerProfile p;
    ASSERT_TRUE(loadControllerTemplate("template-arturia-beatstep", p));
    EXPECT_EQ(p.controls.size(), 34u); // +2 (Play/Stop, MMC) over the previous 32.
    int encoders = 0, pads = 0, buttons = 0;
    for (const auto& c : p.controls) {
        switch (c.kind) {
        case ControlKind::encoder:
            ++encoders;
            EXPECT_EQ(c.message.type, MessageType::cc);
            EXPECT_EQ(c.message.channel, 1);
            break;
        case ControlKind::pad:
            ++pads;
            EXPECT_EQ(c.message.type, MessageType::note);
            EXPECT_EQ(c.message.channel, 1);
            break;
        case ControlKind::button:
            // Play/Stop -- MMC, no MIDI channel.
            ++buttons;
            EXPECT_EQ(c.message.type, MessageType::mmc);
            EXPECT_EQ(c.message.channel, 0);
            break;
        default:
            ADD_FAILURE() << "unexpected kind for " << c.id.toStdString();
        }
    }
    EXPECT_EQ(encoders, 16);
    EXPECT_EQ(pads, 16);
    EXPECT_EQ(buttons, 2);
    // Verify specific CC/note numbers
    auto findControl = [&p](const juce::String& id) -> const Control* {
        for (const auto& c : p.controls)
            if (c.id == id)
                return &c;
        return nullptr;
    };
    const auto* enc9 = findControl("enc9");
    ASSERT_NE(enc9, nullptr);
    EXPECT_EQ(enc9->message.number, 114);
    const auto* pad1 = findControl("pad1");
    ASSERT_NE(pad1, nullptr);
    EXPECT_EQ(pad1->message.number, 44);
    const auto* pad16 = findControl("pad16");
    ASSERT_NE(pad16, nullptr);
    EXPECT_EQ(pad16->message.number, 43);
    const auto* play = findControl("play");
    ASSERT_NE(play, nullptr);
    EXPECT_EQ(play->message.number, kMmcPlay);
    const auto* stop = findControl("stop");
    ASSERT_NE(stop, nullptr);
    EXPECT_EQ(stop->message.number, kMmcStop);

    // The template's actions[] bind Play/Stop to the real transport action ids -- this is what
    // makes them work with no MIDI Learn (docs/control/midi-remote-ui.md
    // #templates-and-importexport). loadControllerTemplate parses actions[] verbatim (control still
    // points at the template's own placeholder ids); applyControllerTemplate is what re-points them
    // at a real profile (see ControllerTemplatesTests.cpp).
    ASSERT_EQ(p.actions.size(), 2u);
    auto findAction = [&p](const juce::String& actionId) -> const Assignment* {
        for (const auto& a : p.actions)
            if (a.target.isAction() && a.target.action.actionId == actionId)
                return &a;
        return nullptr;
    };
    const auto* playAction = findAction("transportPlay");
    ASSERT_NE(playAction, nullptr);
    EXPECT_EQ(playAction->spec, play->message);
    const auto* stopAction = findAction("transportStop");
    ASSERT_NE(stopAction, nullptr);
    EXPECT_EQ(stopAction->spec, stop->message);
}

TEST(ControllerTemplatesVendorTest, GroupingPutsGenericFirstThenVendorsAlphabeticallyPreservingOrder) {
    const auto groups = groupControllerTemplatesByVendor(listControllerTemplates());
    ASSERT_GE(groups.size(), 4u);
    EXPECT_TRUE(groups[0].vendor.isEmpty());
    EXPECT_EQ(groups[0].templates.size(), 4u);
    // Arturia < Korg < Novation alphabetically.
    EXPECT_EQ(groups[1].vendor, "Arturia");
    ASSERT_EQ(groups[1].templates.size(), 2u);
    EXPECT_EQ(groups[2].vendor, "Korg");
    ASSERT_EQ(groups[2].templates.size(), 1u);
    EXPECT_EQ(groups[2].templates[0].id, "template-korg-nanokontrol2");
    EXPECT_EQ(groups[3].vendor, "Novation");
    ASSERT_EQ(groups[3].templates.size(), 1u);
    EXPECT_EQ(groups[3].templates[0].id, "template-novation-launch-control-xl-3");
}

TEST(ControllerTemplatesVendorTest, GroupingWithNoVendorTemplatesIsJustOneGenericGroup) {
    const std::vector<TemplateInfo> onlyGeneric = {
        {"template-a", "A", {}, {}},
        {"template-b", "B", {}, {}},
    };
    const auto groups = groupControllerTemplatesByVendor(onlyGeneric);
    ASSERT_EQ(groups.size(), 1u);
    EXPECT_TRUE(groups[0].vendor.isEmpty());
    EXPECT_EQ(groups[0].templates.size(), 2u);
}

TEST(ControllerTemplatesVendorTest, GroupingWithNoGenericTemplatesOmitsTheGenericGroup) {
    const std::vector<TemplateInfo> onlyVendor = {
        {"template-x", "X", "Zorp", "https://example.invalid/manual"},
    };
    const auto groups = groupControllerTemplatesByVendor(onlyVendor);
    ASSERT_EQ(groups.size(), 1u);
    EXPECT_EQ(groups[0].vendor, "Zorp");
}

// ListControllerTemplates() mirrors a template's own handshake.port -- what AddControllerPopover
// reads to preselect a matching input -- so it must never require loading the whole
// ControllerProfile just to find it (see
// docs/control/midi-remote-device-handshake.md#device-handshake).
TEST(ControllerTemplatesVendorTest, ListingExposesTheLaunchControlXL3PortHintAndNothingElseHasOne) {
    for (const auto& info : listControllerTemplates()) {
        if (info.id == "template-novation-launch-control-xl-3")
            EXPECT_EQ(info.handshakePort, "DAW");
        else
            EXPECT_TRUE(info.handshakePort.isEmpty()) << info.id.toStdString();
    }
}

TEST(ControllerTemplatesVendorTest, AllTemplateIdsAreUniqueAcrossTheWholeLibrary) {
    std::set<juce::String> ids;
    for (const auto& info : listControllerTemplates())
        EXPECT_TRUE(ids.insert(info.id).second) << info.id.toStdString();
}

// Regression test for FRO2957: applying the LCXL3 template left the controller on 'LCXL3 1 MIDI Out'
// (the handshake moves the device to the DAW port, so it heard nothing); every apply path now retargets.
TEST(ControllerTemplatesVendorTest, ApplyingTheLaunchControlXL3TemplateRetargetsTheInputToItsDawPort) {
    ControllerProfile tmpl;
    ASSERT_TRUE(loadControllerTemplate("template-novation-launch-control-xl-3", tmpl));
    const std::vector<ControllerProfile::Input> inputs{{"id-midi", "LCXL3 1 MIDI Out"}, {"id-daw", "LCXL3 1 DAW Out"}};

    ControllerProfile fresh;
    fresh.input = inputs[0];
    const auto result = applyControllerTemplate(fresh, tmpl, inputs);
    EXPECT_TRUE(result.inputRetargeted);
    EXPECT_EQ(fresh.input.identifier, "id-daw");
    EXPECT_EQ(fresh.input.name, "LCXL3 1 DAW Out");

    // An existing controller keeps its own handshake, and the template still moves it.
    ControllerProfile existing;
    existing.input = inputs[0];
    existing.handshake = tmpl.handshake;
    EXPECT_TRUE(applyControllerTemplate(existing, tmpl, inputs).inputRetargeted);
    EXPECT_EQ(existing.input.name, "LCXL3 1 DAW Out");

    // No device list (or the port not plugged in): the input is untouched.
    ControllerProfile offline;
    offline.input = inputs[0];
    EXPECT_FALSE(applyControllerTemplate(offline, tmpl).inputRetargeted);
    EXPECT_EQ(offline.input.name, "LCXL3 1 MIDI Out");
}

// Guard for the template-disagrees-with-device kind: every shipped template that names a handshake
// port lands on that port's input on every apply path, whatever sibling port the controller started on.
TEST(ControllerTemplatesVendorTest, EveryTemplateWithAHandshakePortRetargetsTheInputToIt) {
    int checked = 0;
    for (const auto& info : listControllerTemplates()) {
        if (info.handshakePort.isEmpty())
            continue;
        ControllerProfile tmpl;
        ASSERT_TRUE(loadControllerTemplate(info.id, tmpl)) << info.id.toStdString();
        const juce::String stem = "Device 1 ";
        const std::vector<ControllerProfile::Input> inputs{{"id-other", stem + "MIDI Out"},
                                                           {"id-port", stem + info.handshakePort + " Out"}};
        ControllerProfile fresh;
        fresh.input = inputs[0];
        EXPECT_TRUE(applyControllerTemplate(fresh, tmpl, inputs).inputRetargeted) << info.id.toStdString();
        EXPECT_EQ(fresh.input.identifier, "id-port") << info.id.toStdString();
        ++checked;
    }
    EXPECT_GE(checked, 1);
}
