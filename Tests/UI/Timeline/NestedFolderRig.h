#pragma once

// NestedFolderRig.h: a real timeline panel in a MainComponent, holding folders in folders, for the nested-folder tests.
// An off-screen panel lands every glide at once, so positions are exact.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../MidiRemote/MidiRemoteMockProvider.h"
#include "AppUndoManager.h"
#include "MainComponent/MainComponent.h"
#include "Timeline/TrackFolders.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackDropPreview.h"
#include "UI/Timeline/TrackFolderFold.h"
#include <string>
#include <vector>

// song[ kit[ kick snare ] bass ] keys lead, the rows top to bottom.
struct NestedFolderRig {
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    synth::ui::TimelinePanelComponent* panel = nullptr;
    synth::TrackId kick, snare, bass, keys, lead, kit, song;

    NestedFolderRig() {
        mc.setSize(1400, 900);
        mc.newPatchForTest();
        for (int i = 0; i < 5; ++i)
            mc.simulateAddAudioTrackClick();
        panel = &mc.getTimelinePanel();
        panel->setSize(1400, 700);
        synth::TrackId* added[] = {&kick, &snare, &bass, &keys, &lead};
        const char* names[] = {"kick", "snare", "bass", "keys", "lead"};
        for (int i = 0; i < 5; ++i) {
            *added[i] = doc().getTracks()[(size_t)i].id;
            doc().setTrackName(*added[i], names[i]);
        }
        kit = doc().groupTracks({kick, snare}, "kit", 0xff3366aa);
        song = doc().groupTracks({kit, bass}, "song", 0xff66aa33);
        panel->getFolderFoldForTest().landForTest();
    }

    synth::TimelineDoc& doc() { return mc.getTimelineDoc(); }
    const synth::Track& track(synth::TrackId id) { return *doc().getTrack(id); }
    int indexOf(synth::TrackId id) { return synth::rowIndexOf(doc().getTracks(), id); }
    synth::ui::TimelineTrackHeaderComponent& row(synth::TrackId id) { return *panel->getTrackHeaderAt(indexOf(id)); }
    synth::ui::TrackDropPreview& preview() { return panel->dropPreview(); }
    void land() { panel->getFolderFoldForTest().landForTest(); }

    // The list as an indented outline, "song[kit[kick snare] bass] keys lead".
    std::string outline() {
        std::string text;
        std::vector<synth::TrackId> open;
        const auto closeTo = [&](synth::TrackId parent) {
            for (; !open.empty() && !(open.back() == parent); open.pop_back())
                text += "]";
        };
        for (const auto& t : doc().getTracks()) {
            closeTo(t.folder);
            if (!text.empty() && text.back() != '[')
                text += " ";
            text += t.name.toStdString();
            if (t.kind == synth::TrackKind::Folder) {
                text += "[";
                open.push_back(t.id);
            }
        }
        closeTo({});
        return text;
    }

    // ---- a real mouse drag of one row, by y in the header list ----
    synth::ui::TimelineTrackHeaderComponent* held = nullptr;
    float pressY = 0.0f;
    float y(float listY) {
        return held->getLocalPoint(&panel->getTrackHeaderListForTest(), juce::Point<float>(0, listY)).y;
    }
    void press(synth::TrackId id) {
        held = &row(id);
        pressY = (float)held->getY() + 6.0f;
        held->mouseDown(makeClickEvent(*held, {3.0f, y(pressY)}));
    }
    void moveTo(float listY) { held->mouseDrag(makeDragEvent(*held, {3.0f, y(listY)}, {3.0f, y(pressY)})); }
    void release(float listY) { held->mouseUp(makeClickEvent(*held, {3.0f, y(listY)})); }
    void drag(synth::TrackId id, float toListY) {
        press(id);
        moveTo(pressY + (toListY > pressY ? 8.0f : -8.0f));
        moveTo(toListY);
        release(toListY);
        land();
    }
    float middleOf(synth::TrackId id) { return (float)row(id).getBounds().getCentreY(); }

    std::vector<synth::TrackId> litFolders() {
        std::vector<synth::TrackId> lit;
        for (const auto& t : doc().getTracks())
            if (preview().litAmount(t.id) > 0.5f)
                lit.push_back(t.id);
        return lit;
    }
};

inline juce::KeyPress nestedFolderKey(int key, int mods = 0) {
    return juce::KeyPress(key, juce::ModifierKeys(mods), 0);
}
