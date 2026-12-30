// AllEqsHostScan.cpp -- the whole-song scan in the window (docs/layout/visualizers.md#scanning-the-whole-song): the
// button, the counts on the rows, the lines under them and the popover with a track's places. The host alone listens to
// the scan; everything it shows is a plain value worked out here.
#include "AllEqsHost.h"
#include "AllEqsTrackList.h"
#include "AllEqsWindow.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/ModuleViews/EQCompare/EqCompareSource.h"
#include "UI/ModuleViews/EQScan/EqClashPlacesMenu.h"
#include "UI/ModuleViews/EQScan/EqScanText.h"

namespace synth::ui {

namespace {
using State = EqClashScan::State;

juce::String& lastSaid() {
    static juce::String words;
    return words;
}

void announce(const juce::String& words) {
    if (words.isEmpty())
        return;
    lastSaid() = words;
    juce::AccessibilityHandler::postAnnouncement(words, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

std::vector<EqClashPlacesPopover::SectionSpan> sectionsUntil(const synth::TimelineDoc* doc, double endBeat) {
    std::vector<EqClashPlacesPopover::SectionSpan> spans;
    if (doc == nullptr)
        return spans;
    for (const auto& placement : doc->getPlacements())
        for (const auto& section : doc->getSections())
            if (section.id == placement.section && placement.startBeat < endBeat)
                spans.push_back({section.name, placement.startBeat,
                                 juce::jmin(endBeat, placement.startBeat + section.lengthBeats)});
    return spans;
}

std::optional<int> currentOf(const EqClashScan& scan, const std::vector<synth::ClashPlace>& places) {
    const auto at = std::find_if(places.begin(), places.end(), [&](const auto& place) { return scan.isAt(place); });
    return at != places.end() ? std::optional<int>((int)(at - places.begin())) : std::nullopt;
}

} // namespace

juce::String AllEqsHost::takeLastAnnouncementForTest() { return std::exchange(lastSaid(), {}); }

// Called after anything that can change an answer, and for every percent of a running scan: each part compares what it
// is given with what it shows.
void AllEqsHost::followScan() {
    auto* window = getWindow();
    if (window == nullptr || scan_ == nullptr)
        return;
    auto& shell = window->getShell();
    const auto state = scan_->state();
    const bool finished = scanning_ && state == State::Done && !scanStopped_;
    scanning_ = state == State::Scanning;
    if (!scanning_) {
        scanStale_ = state == State::Stale;
        scanStopped_ = false;
    }
    const auto problem = scan_->problem();
    if (problem != scanRefusal_)
        scanRefusal_.clear();

    shell.setScanning(scanning_);
    shell.getToolbar().showScan({true, state, scanning_ ? juce::roundToInt(scan_->progress() * 100.0) : 0, problem});
    const auto look = scanLook(*scan_);
    shell.getList().showScan(look);
    followPlaces(look);
    if (finished)
        announce(look.note.isEmpty() ? look.result : look.result + ". " + look.note);
}

// A running scan shows the counts of the one before it.
EqScanListLook AllEqsHost::scanLook(const EqClashScan& scan) {
    EqScanListLook look;
    look.result = scanRefusal_;
    const auto edited = getEditedEq();
    const auto* row = getWindow()->getShell().getList().getDirectory().rowOfEq(edited);
    if (row == nullptr || scan.scannedMap() == nullptr)
        return look;
    look.edited = row->channel;
    look.stale = scanStale_;
    const bool scanned = scan.scannedEq(edited);
    if (scanned)
        for (const auto& track : getWindow()->getShell().getList().comparableTracks())
            if (const auto places = scan.placesFor(edited, track.id); !places.empty())
                look.counts[track.id] = (int)places.size();
    if (look.result.isNotEmpty())
        return look;
    if (look.stale) {
        look.result = "The song changed since the scan";
        return look;
    }
    look.note = scan.note();
    if (!scanned)
        look.result = "Scan again to check " + look.edited;
    else if (scan.wasSilent(edited))
        look.result = look.edited + " is silent in the song";
    else
        look.result = scanResultText(look.edited, (int)look.counts.size());
    return look;
}

void AllEqsHost::pressScan() {
    if (scan_ == nullptr)
        return;
    if (scan_->state() == State::Scanning) {
        scanStopped_ = true;
        scan_->cancel();
        return;
    }
    if (auto& pane = window_->getShell().getListPane(); !pane.isShown())
        pane.toggle(); // the counts are in it
    scanRefusal_ = scan_->problem();
    announce(scanRefusal_);
    if (scanRefusal_.isEmpty())
        scan_->start();
    followScan();
}

void AllEqsHost::showPlaces(const juce::String& strip) {
    auto* window = getWindow();
    auto* count = window != nullptr ? window->getShell().getList().findCount(strip) : nullptr;
    if (count == nullptr || scan_ == nullptr || scanning_)
        return;
    const auto edited = getEditedEq();
    EqClashPlacesPopover::View view;
    view.track = count->getLook().track;
    view.edited = count->getLook().edited;
    view.places = scan_->placesFor(edited, strip);
    view.current = currentOf(*scan_, view.places);
    view.stale = scanStale_;
    view.endBeat = scan_->scannedEndBeat();
    view.map = *scan_->scannedMap();
    view.sections = sectionsUntil(project_ != nullptr ? project_->document() : nullptr, view.endBeat);

    placesEq_ = edited;
    if (places_ == nullptr)
        places_ = makePlacesMenu();
    places_->toggle(*count, strip, std::move(view));
}

std::unique_ptr<EqClashPlacesMenu> AllEqsHost::makePlacesMenu() {
    const juce::WeakReference<AllEqsHost> weak(this);
    const auto shell = [weak] {
        auto* window = weak != nullptr ? weak->getWindow() : nullptr;
        return window != nullptr ? &window->getShell() : nullptr;
    };
    EqClashPlacesMenu::Owner owner;
    owner.goTo = [weak](const synth::ClashPlace& place) {
        if (weak != nullptr && weak->scan_ != nullptr)
            weak->scan_->goTo(place);
    };
    owner.playheadBeat = [weak] {
        return weak != nullptr && weak->scan_ != nullptr ? weak->scan_->playheadBeat() : 0.0;
    };
    owner.onKey = [shell](const juce::KeyPress& key) { return shell() != nullptr && shell()->menuKey(key); };
    owner.findCount = [shell](const juce::String& strip) -> EqClashCount* {
        return shell() != nullptr ? shell()->getList().findCount(strip) : nullptr;
    };
    owner.fallbackFocus = [shell]() -> juce::Component* {
        return shell() != nullptr ? &shell()->getList().getRowsArea() : nullptr;
    };
    return std::make_unique<EqClashPlacesMenu>(std::move(owner));
}

EqClashPlacesPopover* AllEqsHost::getPlacesForTest() const { return places_ != nullptr ? places_->content() : nullptr; }

void AllEqsHost::closePlaces() {
    if (places_ != nullptr)
        places_->close();
}

// The places are those of the scan it was opened on: a new scan, another EQ or a track that has gone closes it.
void AllEqsHost::followPlaces(const EqScanListLook& scan) {
    auto* content = places_ != nullptr ? places_->content() : nullptr;
    if (content == nullptr)
        return;
    const auto* count = getWindow()->getShell().getList().findCount(places_->getStrip());
    if (scanning_ || count == nullptr || getEditedEq() != placesEq_)
        closePlaces();
    else
        content->update(count->getLook().track, scan.edited, currentOf(*scan_, content->getView().places), scan.stale);
}

} // namespace synth::ui
