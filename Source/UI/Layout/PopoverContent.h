#pragma once

// PopoverContent.h -- what popover content implements to take part in the shared popover path (PopupHost.h). Kept apart
// so a content class names its base without including the launch machinery.
#include <juce_graphics/juce_graphics.h>

namespace synth::ui {

class AppUndoAware {
public:
    virtual ~AppUndoAware() = default;
    /** The app is about to run undo or redo (the key has just been handed over): put back anything the popover has
     *  changed live and not recorded, so the undo works on the project as it was. */
    virtual void appAboutToUndoOrRedo() {}
    /** The app has just run undo or redo. Re-read what is shown, or close the popover without applying anything. */
    virtual void appUndoneOrRedone() = 0;
};

/** Mixin for popover content that changes things live and must put them back when the user presses Escape (the colour
 *  picker restores its colour). A click away commits, so only Escape calls it. */
class PopoverContent {
public:
    virtual ~PopoverContent() = default;
    virtual void onPopoverCancel() {}
    /** The popover starts to close, whichever way, its fade still ahead: for content that must stop something at once.
     *  Can be called again before the content is gone. */
    virtual void onPopoverLeaving() {}
    /** True when the popover grows out of the row or button that opened it and shrinks back into it, instead of
     *  rising out of it. */
    virtual bool growsFromOpener() const { return false; }
    /** The largest size the content takes while it is open. The box then opens on a side of its button that has room
     * for it and stays on that side as the content resizes. Empty: the content keeps its size. */
    virtual juce::Point<int> largestSize() const { return {}; }
    /** A popover asked to open above its button (PopoverOptions::preferAbove) says how tall the content may be there,
     * before it picks its side: content that can scroll shortens itself to that. */
    virtual void fitRoomAbove(int /*height*/) {}
    /** True keeps the popover open while another app is in front (something is about to be dragged in from there). */
    virtual bool staysWhileAppIsBehind() const { return false; }
};

} // namespace synth::ui
