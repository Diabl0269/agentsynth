// Concern: what the OS does when files are dragged from the Finder onto the window, and what picking a file in the
// MIDI file dialogs does. The drag goes to the window's peer, the same entry a real drag uses, so JUCE picks the
// target component and calls its FileDragAndDropTarget methods itself.

#include "TestMode/TestModeFileDrop.h"
#include "MainComponent/MainComponent.h"
#include "TestMode/TestModeComponents.h"

namespace synth::testmode {

namespace {

MainComponent* dropMainComponent() {
    if (auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow()))
        return dynamic_cast<MainComponent*>(window->getContentComponent());
    return nullptr;
}

// {id, x?, y?, files: ["/abs/path", ...], phase?: "move" | "drop" (default) | "exit"}: the files held over that point,
// let go there, or taken away again.
StepResult cmdDropFiles(const juce::var& args, Scratch&, int) {
    const auto found = findComponent(args.getProperty("id", {}).toString());
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    auto* peer = found.component->getPeer();
    if (peer == nullptr)
        return StepResult::failed("dropFiles: the component is not on screen");
    juce::ComponentPeer::DragInfo info;
    if (const auto* files = args.getProperty("files", {}).getArray())
        for (const auto& file : *files)
            info.files.add(file.toString());
    if (info.files.isEmpty())
        return StepResult::failed("dropFiles takes {id, x?, y?, files: [..], phase?}");
    const auto centre = found.component->getLocalBounds().getCentre();
    const juce::Point<int> local(args.hasProperty("x") ? (int)args["x"] : centre.x,
                                 args.hasProperty("y") ? (int)args["y"] : centre.y);
    info.position = peer->getComponent().getLocalPoint(found.component, local);

    const auto phase = args.getProperty("phase", "drop").toString();
    bool taken = false;
    if (phase == "move")
        taken = peer->handleDragMove(info);
    else if (phase == "exit")
        taken = peer->handleDragExit(info);
    else if (phase == "drop")
        taken = peer->handleDragMove(info) && peer->handleDragDrop(info);
    else
        return StepResult::failed("dropFiles: phase is move, drop or exit");
    auto* o = new juce::DynamicObject();
    o->setProperty("taken", taken);
    return StepResult::done(juce::var(o));
}

// {path?}: what choosing that file in Export MIDI's and Import MIDI's dialogs does, without the dialog; Export MIDI's
// range question is answered "Whole arrangement". No path puts the real dialogs back.
StepResult cmdMidiFilePick(const juce::var& args, Scratch&, int) {
    auto* mc = dropMainComponent();
    if (mc == nullptr)
        return StepResult::failed("no main window");
    const auto path = args.getProperty("path", {}).toString();
    if (path.isEmpty()) {
        mc->midiExportSeams.rangePrompt = nullptr;
        mc->midiExportSeams.filePrompt = nullptr;
        mc->midiExportSeams.importPrompt = nullptr;
    } else {
        const juce::File file(path);
        const auto answer = [file](std::function<void(const juce::File&)> onFile) { onFile(file); };
        mc->midiExportSeams.rangePrompt = [](std::function<void(MidiExportRange)> onChoice) {
            onChoice(MidiExportRange::WholeArrangement);
        };
        mc->midiExportSeams.filePrompt = answer;
        mc->midiExportSeams.importPrompt = answer;
    }
    auto* o = new juce::DynamicObject();
    o->setProperty("path", path);
    return StepResult::done(juce::var(o));
}

// {title}: the app command of that name runs, as picking its menu bar item does (test mode has no menu bar to click).
StepResult cmdMenuCommand(const juce::var& args, Scratch&, int) {
    auto* mc = dropMainComponent();
    if (mc == nullptr)
        return StepResult::failed("no main window");
    const auto title = args.getProperty("title", {}).toString();
    auto& manager = mc->getCommandManager();
    for (int i = 0; i < manager.getNumCommands(); ++i)
        if (const auto* info = manager.getCommandForIndex(i); info->shortName == title) {
            if (!manager.invokeDirectly(info->commandID, false))
                return StepResult::failed("menuCommand: '" + title + "' cannot run now");
            return StepResult::done(juce::var(new juce::DynamicObject()));
        }
    return StepResult::failed("menuCommand: no command named '" + title + "'");
}

} // namespace

void registerFileDropCommands(CommandTable& table) {
    table.add("dropFiles", {cmdDropFiles});
    table.add("midiFilePick", {cmdMidiFilePick});
    table.add("menuCommand", {cmdMenuCommand});
}

} // namespace synth::testmode
