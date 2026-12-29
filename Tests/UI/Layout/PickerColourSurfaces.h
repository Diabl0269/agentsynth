// PickerColourSurfaces.h -- the one list of colour picker users. Everything that opens a ColourPickerPopup is an entry
// here with every surface that shows the edited colour, and PickerColourSurfacesTests walks the list: a colour picked
// in one step eases on all of them, a dragged one lands at once (docs/layout/undo-glide.md, "A picked colour glides, a
// dragged one does not"). A new picker adds an entry, or an exclusion with its reason in pickerSites().
#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace picker_colour_test {

/** One place the edited colour is drawn. */
struct Shown {
    std::string name;
    std::function<juce::Colour()> drawn;
    /** Advances its ease to an absolute time after the last change. */
    std::function<void(double)> step;
};

class PickerUser {
public:
    virtual ~PickerUser() = default;
    /** The picker the user opens, built by the app's own code and not launched. It dies before this object. */
    virtual std::unique_ptr<juce::Component> openPicker() = 0;
    /** What the app runs by itself after a colour is written (a poll, a message). */
    virtual void refresh() {}
    virtual std::vector<Shown> shown() = 0;
};

struct Entry {
    const char* name;
    std::function<std::unique_ptr<PickerUser>()> make;
};

const std::vector<Entry>& pickerUsers();

void appendAppUsers(std::vector<Entry>& list);      // UndoGlideSurfacesColourTrack.cpp
void appendTimelineUsers(std::vector<Entry>& list); // PickerColourSurfacesTimeline.cpp
void appendGraphUsers(std::vector<Entry>& list);    // PickerColourSurfacesGraph.cpp
void appendShapeUsers(std::vector<Entry>& list);    // PickerColourSurfacesShapes.cpp
void appendDrumPadUsers(std::vector<Entry>& list);  // UndoGlideSurfacesColour.cpp

/** How many pickers a Source file builds, and the entry that covers them (or why none does). */
struct Site {
    int count;
    const char* coveredBy;
};
const std::map<std::string, Site>& pickerSites();

/** Lets every colour ease run without a window on screen, for as long as it lives. */
struct OffScreenEases {
    OffScreenEases();
    ~OffScreenEases();
};

} // namespace picker_colour_test
