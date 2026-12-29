// PickerColourSurfacesTimeline.cpp -- picker users on the timeline: an automation lane with its modulator row, the
// routing pane, a section and a ruler marker. The tracks and the mixer strip are in UndoGlideSurfacesColourTrack.cpp.
#include "../Timeline/AutomationLanes/AutomationLanesModulatorHost.h"
#include "../Timeline/TimelineSectionStrip/TimelineSectionStripFixture.h"
#include "AppUndoManager.h"
#include "PickerColourSurfaces.h"
#include "Transport/TransportService.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineRoutingPane/TimelineRoutingPane.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TrackColour.h"
#include "UI/Timeline/TrackColourPicker.h"

namespace picker_colour_test {

namespace {

std::unique_ptr<juce::Component> trackPicker(synth::TimelineDoc& doc, AppUndoManager& undo, synth::TrackId track) {
    synth::ui::TrackColourPickerContext context;
    context.doc = &doc;
    context.targets = {track};
    context.performEdit = [&](const std::function<void()>& edit) { undo.recordTimelineChange(doc, edit); };
    return synth::ui::buildTrackColourPicker(context, track);
}

/** An automation lane with an LFO routing under a track: the lane header's stripe and the modulator row's tag. */
class LaneRows : public PickerUser {
public:
    LaneRows() {
        h_.host.modulators.push_back(modulator_rows_test::lfoInfo("1"));
        track_ = h_.f.doc.addTrack(synth::TrackKind::Midi, "Bass");
        cutoff_ = h_.f.addLane(track_, "cutoff");
        h_.f.panel.setTrackAutomationExpanded(track_, true);
        for (const auto& place : shown())
            place.step(1000.0);
    }
    std::unique_ptr<juce::Component> openPicker() override { return trackPicker(h_.f.doc, h_.f.undo, track_); }
    std::vector<Shown> shown() override {
        return {{"lane header", [this] { return laneHeader()->colourGlide().drawn(0, resting()); },
                 [this](double ms) { laneHeader()->colourGlide().stepForTest(ms); }},
                {"modulator row", [this] { return row()->colourGlide().drawn(0, resting()); },
                 [this](double ms) { row()->colourGlide().stepForTest(ms); }}};
    }

private:
    juce::Colour resting() const {
        return synth::ui::resolveTrackColour(h_.f.doc.getTrack(track_)->colourArgb, 0, false);
    }
    synth::ui::AutomationLaneHeaderComponent* laneHeader() { return h_.f.panel.laneHeaderForTest(cutoff_); }
    synth::ui::ModulatorRow* row() { return h_.f.panel.getAutomationLanes().modulatorRowFor(cutoff_, 0); }

    OffScreenEases offScreen_;
    modulator_rows_test::HostedLanes h_;
    synth::TrackId track_;
    synth::LaneId cutoff_;
};

class RoutingPane
    : public PickerUser
    , private synth::TimelineDoc::Listener {
public:
    RoutingPane() {
        pane_.setDoc(&doc_);
        pane_.setUndoManager(&undo_);
        pane_.setSize(260, 400);
        track_ = doc_.addTrack(synth::TrackKind::Midi, "Lead");
        pane_.setTrack(track_);
        doc_.addListener(this);
    }
    ~RoutingPane() override { doc_.removeListener(this); }
    std::unique_ptr<juce::Component> openPicker() override { return trackPicker(doc_, undo_, track_); }
    std::vector<Shown> shown() override {
        return {{"pane stripe", [this] { return pane_.getDrawnColour(); },
                 [this](double ms) { pane_.colourGlide().stepForTest(ms); }}};
    }

private:
    void timelineChanged(const synth::TimelineDoc&) override { pane_.refresh(); }

    OffScreenEases offScreen_;
    synth::TimelineDoc doc_;
    AppUndoManager undo_;
    synth::ui::TimelineRoutingPane pane_;
    synth::TrackId track_;
};

class SectionBlock
    : public PickerUser
    , private synth::TimelineDoc::Listener {
public:
    SectionBlock() {
        f_.doc.addClip(f_.track, 0.0, 4.0, "Intro clip");
        f_.doc.makeSection(0.0, 8.0, "Intro", 0xff56D4C0, 0.5);
        f_.strip.refresh();
        placement_ = f_.doc.getPlacements().front().id;
        section_ = f_.doc.getPlacements().front().section;
        f_.doc.addListener(this);
    }
    ~SectionBlock() override { f_.doc.removeListener(this); }
    std::unique_ptr<juce::Component> openPicker() override { return f_.strip.createColourPickerForTest(placement_); }
    std::vector<Shown> shown() override {
        return {{"section block", [this] { return f_.strip.getDrawnSectionColour(section_); },
                 [this](double ms) { f_.strip.colourGlide().stepForTest(ms); }}};
    }

private:
    void timelineChanged(const synth::TimelineDoc&) override { f_.strip.refresh(); }

    OffScreenEases offScreen_;
    sectionstrip_test::StripFixture f_;
    synth::PlacementId placement_;
    synth::SectionId section_;
};

class RulerMarker
    : public PickerUser
    , private synth::TimelineDoc::Listener {
public:
    RulerMarker() {
        state_.pixelsPerBeat = 40.0;
        state_.firstVisibleBeat = 0.0;
        transport_.prepare(48000.0, 512);
        ruler_.setTransport(&transport_);
        ruler_.setTimelineDoc(&doc_);
        ruler_.setUndoManager(&undo_);
        ruler_.setSize(800, 48);
        marker_ = doc_.addMarker(2.0, "Intro", 0xff2288AA);
        ruler_.syncMarkerColours();
        doc_.addListener(this);
    }
    ~RulerMarker() override { doc_.removeListener(this); }
    std::unique_ptr<juce::Component> openPicker() override { return ruler_.createMarkerColourPickerForTest(marker_); }
    std::vector<Shown> shown() override {
        return {
            {"marker flag",
             [this] { return ruler_.getDrawnMarkerColour(marker_, juce::Colour(doc_.getMarker(marker_)->colourArgb)); },
             [this](double ms) { ruler_.colourGlide().stepForTest(ms); }}};
    }

private:
    void timelineChanged(const synth::TimelineDoc&) override { ruler_.syncMarkerColours(); }

    OffScreenEases offScreen_;
    synth::ui::TimelineViewState state_;
    synth::TransportService transport_;
    synth::TimelineDoc doc_;
    AppUndoManager undo_;
    synth::ui::TimelineRulerComponent ruler_{state_};
    synth::MarkerId marker_;
};

} // namespace

void appendTimelineUsers(std::vector<Entry>& list) {
    list.push_back({"Automation lane", [] { return std::make_unique<LaneRows>(); }});
    list.push_back({"Routing pane", [] { return std::make_unique<RoutingPane>(); }});
    list.push_back({"Section", [] { return std::make_unique<SectionBlock>(); }});
    list.push_back({"Ruler marker", [] { return std::make_unique<RulerMarker>(); }});
}

} // namespace picker_colour_test
