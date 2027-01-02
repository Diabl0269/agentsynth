// Concern: the test-mode command registry -- one handler per protocol command, all run on the message thread.

#include "TestMode/TestModeCommands.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentReviewChat.h"
#include "MainComponent/MainComponentSnippetShareSeams.h"
#include "Plugin/Hosting/HostedPluginBackend.h"
#include "Plugin/Hosting/HostedPluginSleepGuard.h"
#include "ProjectBundle.h"
#include "TestMode/TestModeAiAnswer.h"
#include "TestMode/TestModeAudioDevice.h"
#include "TestMode/TestModeAudioPump.h"
#include "TestMode/TestModeComponents.h"
#include "TestMode/TestModeFeedVisual.h"
#include "TestMode/TestModeFileDrop.h"
#include "TestMode/TestModeInput.h"
#include "TestMode/TestModeMidiInject.h"
#include "TestMode/TestModePopWatch.h"
#include "TestMode/TestModePresentedFrame.h"
#include "TestMode/TestModeScreenFrame.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeImport.h"
#include "UI/Layout/KeyGlide/KeyGlideHost.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include <cmath>
#if JUCE_WINDOWS
#include <process.h>
#else
#include <unistd.h>
#endif

namespace synth::testmode {

namespace {

constexpr int kDefaultDragSteps = 12;

int processId() {
#if JUCE_WINDOWS
    return _getpid();
#else
    return static_cast<int>(getpid());
#endif
}

juce::var pointToVar(juce::Point<int> p) {
    auto* o = new juce::DynamicObject();
    o->setProperty("x", p.x);
    o->setProperty("y", p.y);
    return juce::var(o);
}

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields) {
    auto* o = new juce::DynamicObject();
    for (const auto& [key, value] : fields)
        o->setProperty(key, value);
    return juce::var(o);
}

// The component named by args.<key>, or an error result.
Lookup lookupArg(const juce::var& args, const char* key) {
    const auto id = args.getProperty(key, {}).toString();
    if (id.isEmpty()) {
        Lookup missing;
        missing.error = juce::String("missing \"") + key + "\"";
        return missing;
    }
    return findComponent(id);
}

juce::Point<int> localPointArg(const juce::var& args, const Lookup& found, const char* xKey, const char* yKey) {
    const auto centre = found.anchor.value_or(centreOf(*found.component));
    return {args.hasProperty(xKey) ? static_cast<int>(args[xKey]) : centre.x,
            args.hasProperty(yKey) ? static_cast<int>(args[yKey]) : centre.y};
}

// The modifier names of args.mods: one string ("shift") or a list of strings. Anything else sets `error` rather than
// being dropped, so a typo in a scenario never silently clicks without its modifier.
juce::ModifierKeys modifiersArg(const juce::var& args, juce::String& error) {
    const auto value = args.getProperty("mods", {});
    juce::StringArray names;
    if (const auto* list = value.getArray()) {
        for (const auto& item : *list) {
            if (!item.isString()) {
                error = "\"mods\" must hold modifier names (cmd, shift, alt, ctrl)";
                return {};
            }
            names.add(item.toString());
        }
    } else if (value.isString()) {
        names.add(value.toString());
    } else if (!value.isVoid()) {
        error = "\"mods\" must be a modifier name or a list of them (cmd, shift, alt, ctrl)";
        return {};
    }
    return modifiersFromNames(names, error);
}

MainComponent* mainComponent() {
    if (auto* window = dynamic_cast<juce::ResizableWindow*>(findMainWindow()))
        return dynamic_cast<MainComponent*>(window->getContentComponent());
    return nullptr;
}

StepResult cmdPing(const juce::var&, Scratch&, int) {
    const auto version = juce::JUCEApplicationBase::getInstance() != nullptr
                             ? juce::JUCEApplicationBase::getInstance()->getApplicationVersion()
                             : juce::String();
    return StepResult::done(object({{"pid", processId()}, {"version", version}}));
}

StepResult cmdList(const juce::var& args, Scratch&, int) {
    const int depth = args.hasProperty("depth") ? static_cast<int>(args["depth"]) : 6;
    const bool all = static_cast<bool>(args.getProperty("all", false));
    if (args.hasProperty("root")) {
        const auto found = lookupArg(args, "root");
        return found.component != nullptr ? StepResult::done(describeTree(*found.component, depth, all))
                                          : StepResult::failed(found.error);
    }
    juce::Array<juce::var> tops;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent(i); top != nullptr && (all || top->isShowing()))
            tops.add(describeTree(*top, depth, all));
    return StepResult::done(tops);
}

StepResult cmdClick(const juce::var& args, Scratch&, int) {
    const auto found = lookupArg(args, "id");
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    juce::String error;
    const auto keys = modifiersArg(args, error);
    const auto button = args.getProperty("button", "left").toString() == "right" ? Button::right : Button::left;
    if (error.isNotEmpty())
        return StepResult::failed(error);
    const auto point = localPointArg(args, found, "x", "y");
    const int clicks = args.hasProperty("clicks") ? static_cast<int>(args["clicks"]) : 1;
    const auto id = found.component->getComponentID(); // read first: the input may destroy the component
    if (!click(*found.component, point, button, clicks, keys, error))
        return StepResult::failed(error);
    return StepResult::done(object({{"id", id}, {"point", pointToVar(point)}}));
}

// The rest of a wheel series: one more event every `everyMs`, each `decay` times the last, so a swipe or a fling is on
// the screen over time while the command has already answered. Stops when the target is gone.
void sendWheelSeries(juce::Component::SafePointer<juce::Component> target, juce::Point<int> point, float dx, float dy,
                     juce::ModifierKeys keys, bool smooth, bool inertial, int remaining, int everyMs, float decay) {
    if (target == nullptr || remaining <= 0)
        return;
    juce::String error;
    wheel(*target, point, dx, dy, keys, error, smooth, inertial);
    if (remaining > 1)
        juce::Timer::callAfterDelay(everyMs, [=] {
            sendWheelSeries(target, point, dx * decay, dy * decay, keys, smooth, inertial, remaining - 1, everyMs,
                            decay);
        });
}

StepResult cmdWheel(const juce::var& args, Scratch&, int) {
    const auto found = lookupArg(args, "id");
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    juce::String error;
    const auto keys = modifiersArg(args, error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    const auto point = localPointArg(args, found, "x", "y");
    const float dx = args.hasProperty("dx") ? static_cast<float>(static_cast<double>(args["dx"])) : 0.0f;
    const float dy = args.hasProperty("dy") ? static_cast<float>(static_cast<double>(args["dy"])) : 0.0f;
    const bool inertial = static_cast<bool>(args.getProperty("inertial", false));
    const bool smooth = static_cast<bool>(args.getProperty("smooth", false));
    const int count = juce::jlimit(1, 400, static_cast<int>(args.getProperty("count", 1)));
    const auto id = found.component->getComponentID();
    const juce::Component::SafePointer<juce::Component> target(found.component);
    if (!wheel(*found.component, point, dx, dy, keys, error, smooth, inertial))
        return StepResult::failed(error);
    if (count > 1) {
        const int everyMs = juce::jlimit(1, 1000, static_cast<int>(args.getProperty("everyMs", 8)));
        const float decay = static_cast<float>(static_cast<double>(args.getProperty("decay", 1.0)));
        juce::Timer::callAfterDelay(everyMs, [=] {
            sendWheelSeries(target, point, dx * decay, dy * decay, keys, smooth, inertial, count - 1, everyMs, decay);
        });
    }
    return StepResult::done(object({{"id", id}, {"point", pointToVar(point)}}));
}

void sendPinchSeries(juce::Component::SafePointer<juce::Component> target, juce::Point<int> point, float scale,
                     juce::ModifierKeys keys, int remaining, int everyMs) {
    if (target == nullptr || remaining <= 0)
        return;
    juce::String error;
    magnify(*target, point, scale, keys, error);
    if (remaining > 1)
        juce::Timer::callAfterDelay(everyMs,
                                    [=] { sendPinchSeries(target, point, scale, keys, remaining - 1, everyMs); });
}

// A trackpad pinch: one step of it, or a series like the wheel's.
StepResult cmdMagnify(const juce::var& args, Scratch&, int) {
    const auto found = lookupArg(args, "id");
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    juce::String error;
    const auto keys = modifiersArg(args, error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    const auto scale = static_cast<float>(static_cast<double>(args.getProperty("scale", 0.0)));
    if (!(scale > 0.0f))
        return StepResult::failed("magnify needs a scale above 0 (1.1 zooms in, 0.9 out)");
    const auto point = localPointArg(args, found, "x", "y");
    const int count = juce::jlimit(1, 400, static_cast<int>(args.getProperty("count", 1)));
    const auto id = found.component->getComponentID();
    const juce::Component::SafePointer<juce::Component> target(found.component);
    if (!magnify(*found.component, point, scale, keys, error))
        return StepResult::failed(error);
    if (count > 1) {
        const int everyMs = juce::jlimit(1, 1000, static_cast<int>(args.getProperty("everyMs", 8)));
        juce::Timer::callAfterDelay(everyMs, [=] { sendPinchSeries(target, point, scale, keys, count - 1, everyMs); });
    }
    return StepResult::done(object({{"id", id}, {"point", pointToVar(point)}}));
}

// A mouse move with no button down: what a user does to rest the pointer on something (a hover, a tooltip).
StepResult cmdHover(const juce::var& args, Scratch&, int) {
    const auto found = lookupArg(args, "id");
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    const auto point = localPointArg(args, found, "x", "y");
    juce::String error;
    const auto id = found.component->getComponentID();
    if (!sendMouse({found.component, point, juce::ModifierKeys(), false, Button::left}, error))
        return StepResult::failed(error);
    return StepResult::done(object({{"id", id}, {"point", pointToVar(point)}}));
}

// The content of the window holding `id` becomes width x height, as a drag on the window's corner would make it (a
// native title bar's corner is not a component, so no `drag` reaches it).
StepResult cmdResizeWindow(const juce::var& args, Scratch&, int) {
    const auto found = lookupArg(args, "id");
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    auto* window = dynamic_cast<juce::ResizableWindow*>(found.component->getTopLevelComponent());
    const int width = static_cast<int>(args.getProperty("width", 0));
    const int height = static_cast<int>(args.getProperty("height", 0));
    if (window == nullptr || width <= 0 || height <= 0)
        return StepResult::failed("resizeWindow needs an id inside a resizable window, and a width and height");
    window->setContentComponentSize(width, height);
    return StepResult::done(object({{"width", width}, {"height", height}}));
}

// One held-button step apart from the others, so a scenario can read the app with the button still down. `press`
// arrives first and then presses, as a hand does; a release is sent where the pointer ends up.
StepResult sendHeldMouse(const juce::var& args, bool buttonDown, bool arriveFirst) {
    const auto found = lookupArg(args, "id");
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    juce::String error;
    const auto keys = modifiersArg(args, error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    const auto point = localPointArg(args, found, "x", "y");
    // Held-button steps go to the window the press happened in, as the OS sends them, so a move past the window's
    // edge reaches the drag as a real mouse's does; `captured: false` refuses a point outside the target's window.
    const bool captured = static_cast<bool>(args.getProperty("captured", true));
    const auto id = found.component->getComponentID();
    const juce::Component::SafePointer<juce::Component> target(found.component);
    if (arriveFirst && !sendMouse({found.component, point, keys, false, Button::left, captured}, error))
        return StepResult::failed(error);
    // `clicks: 2` holds the second press of a double-click; both clicks go out here, inside the double-click time.
    if (arriveFirst && static_cast<int>(args.getProperty("clicks", 1)) == 2 &&
        !click(*found.component, point, Button::left, 1, keys, error))
        return StepResult::failed(error);
    if (!sendMouse({target.getComponent(), point, keys, buttonDown, Button::left, captured}, error))
        return StepResult::failed(error);
    return StepResult::done(object({{"id", id}, {"point", pointToVar(point)}}));
}

StepResult cmdMouseDown(const juce::var& args, Scratch&, int) { return sendHeldMouse(args, true, true); }
StepResult cmdMouseMoveHeld(const juce::var& args, Scratch&, int) { return sendHeldMouse(args, true, false); }
StepResult cmdMouseUp(const juce::var& args, Scratch&, int) { return sendHeldMouse(args, false, false); }

// A drag is one hop per mouse event, so timers and async repaints run between the moves (JUCE's drag threshold and
// auto-scroll both depend on that).
StepResult cmdDrag(const juce::var& args, Scratch& s, int attempt) {
    const int steps = juce::jmax(2, args.hasProperty("steps") ? static_cast<int>(args["steps"]) : kDefaultDragSteps);
    juce::String error;
    const auto keys = modifiersArg(args, error);
    if (error.isNotEmpty())
        return StepResult::failed(error);

    const int index = attempt; // 0 press, 1..steps moves, steps + 1 release
    if (!s.vars->hasProperty("ax")) {
        const auto from = lookupArg(args, "from");
        const auto to = lookupArg(args, "to");
        if (from.component == nullptr || to.component == nullptr)
            return StepResult::failed(from.component == nullptr ? from.error : to.error);
        auto* peer = from.component->getPeer();
        if (peer == nullptr || to.component->getPeer() != peer)
            return StepResult::failed("both ends of a drag must be on the same native window");
        auto& top = peer->getComponent();
        const auto a = top.getLocalPoint(from.component, localPointArg(args, from, "fromX", "fromY"));
        const auto b = top.getLocalPoint(to.component, localPointArg(args, to, "toX", "toY"));
        s.target = &top;
        s.vars->setProperty("ax", a.x);
        s.vars->setProperty("ay", a.y);
        s.vars->setProperty("bx", b.x);
        s.vars->setProperty("by", b.y);
    }
    if (s.target == nullptr)
        return StepResult::failed("the window closed during the drag");

    const juce::Point<int> a(s.vars->getProperty("ax"), s.vars->getProperty("ay"));
    const juce::Point<int> b(s.vars->getProperty("bx"), s.vars->getProperty("by"));
    const float t = juce::jlimit(0.0f, 1.0f, static_cast<float>(index) / static_cast<float>(steps));
    const juce::Point<int> where(juce::roundToInt(a.x + (b.x - a.x) * t), juce::roundToInt(a.y + (b.y - a.y) * t));

    MouseStep move{s.target.getComponent(), where, keys, true, Button::left};
    if (index == 0) {
        move.buttonDown = false; // arrive first, then press
        if (!sendMouse(move, error))
            return StepResult::failed(error);
        move.buttonDown = true;
    } else if (index == steps + 1) {
        move.buttonDown = false;
    }
    if (!sendMouse(move, error))
        return StepResult::failed(error);
    return index == steps + 1 ? StepResult::done(object({{"from", pointToVar(a)}, {"to", pointToVar(b)}}))
                              : StepResult::pending();
}

juce::Component* keyTarget(const juce::var& args, juce::String& error) {
    if (!args.hasProperty("target"))
        return findMainWindow();
    const auto found = lookupArg(args, "target");
    if (found.component == nullptr) {
        error = found.error;
        return nullptr;
    }
    if (found.component->getWantsKeyboardFocus())
        found.component->grabKeyboardFocus();
    return found.component;
}

StepResult cmdKey(const juce::var& args, Scratch&, int) {
    juce::String error;
    const auto key = keyPressFromText(args.getProperty("keys", {}).toString(), error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    auto* target = keyTarget(args, error);
    if (target == nullptr)
        return StepResult::failed(error.isNotEmpty() ? error : juce::String("no window"));
    bool handled = false;
    if (!pressKey(*target, key, handled, error))
        return StepResult::failed(error);
    return StepResult::done(object({{"handled", handled}}));
}

bool isArrow(int code) {
    return code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey ||
           code == juce::KeyPress::downKey;
}

// Presses an arrow and keeps it held: every key hold reads it as physically down (with the chord's Shift and Alt)
// until keyUp, so a scenario can film the hold while it runs.
StepResult cmdKeyDown(const juce::var& args, Scratch&, int) {
    juce::String error;
    const auto key = keyPressFromText(args.getProperty("keys", {}).toString(), error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    if (!isArrow(key.getKeyCode()))
        return StepResult::failed("keyDown holds an arrow key only");
    auto* target = keyTarget(args, error);
    if (target == nullptr)
        return StepResult::failed(error.isNotEmpty() ? error : juce::String("no window"));
    auto held = ui::heldKeys().value_or(ui::HeldKeys{});
    held.arrows.insert(key.getKeyCode());
    held.shift = key.getModifiers().isShiftDown();
    held.alt = key.getModifiers().isAltDown();
    held.ctrl = key.getModifiers().isCtrlDown();
    ui::setHeldKeys(held);
    bool handled = false;
    if (!pressKey(*target, key, handled, error))
        return StepResult::failed(error);
    return StepResult::done(object({{"handled", handled}}));
}

// Changes only the keyboard modifiers the app reads as held, as a key the OS holds but never delivered to the
// component: no event is sent and no modifierKeysChanged runs. The last pointer position and any held mouse button
// stay.
StepResult cmdHoldModifiers(const juce::var& args, Scratch&, int) {
    juce::String error;
    const auto keys = modifiersArg(args, error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    const auto point = lastPointerScreenPoint();
    if (!point)
        return StepResult::failed("holdModifiers needs a pointer position: move or press the mouse first");
    ui::setSyntheticPointer(*point, ui::currentModifiers().withOnlyMouseButtons().withFlags(keys.getRawFlags()));
    return StepResult::done(object({{"mods", args.getProperty("mods", juce::var())}}));
}

// A key-up as the OS sends one: the focused component hears that the keys changed, so a hold ends now even with
// animations off (it would otherwise wait for a frame that never comes).
void sendKeyUp() {
    if (auto* window = findMainWindow())
        if (auto* peer = window->getPeer())
            peer->handleKeyUpOrDown(false);
}

// Lets go of the held arrow `keys` names, or of every held key with none named.
StepResult cmdKeyUp(const juce::var& args, Scratch&, int) {
    if (!args.hasProperty("keys")) {
        ui::setHeldKeys(std::nullopt);
        sendKeyUp();
        return StepResult::done(object({{"held", 0}}));
    }
    juce::String error;
    const auto key = keyPressFromText(args.getProperty("keys", {}).toString(), error);
    if (error.isNotEmpty())
        return StepResult::failed(error);
    auto held = ui::heldKeys().value_or(ui::HeldKeys{});
    held.arrows.erase(key.getKeyCode());
    const int left = (int)held.arrows.size();
    ui::setHeldKeys(left > 0 ? std::optional<ui::HeldKeys>(held) : std::nullopt);
    sendKeyUp();
    return StepResult::done(object({{"held", left}}));
}

StepResult cmdGetState(const juce::var& args, Scratch&, int) {
    const auto found = lookupArg(args, "id");
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    auto state = describeState(*found.component);
    // A jack id answers with its card; "anchor" is the jack's centre in the card, where a click with no x/y goes.
    if (found.anchor.has_value())
        if (auto* object = state.getDynamicObject())
            object->setProperty("anchor", pointToVar(*found.anchor));
    return StepResult::done(state);
}

// The "screen" id: the main window with every other window of the app and the pointer, as a user sees it.
StepResult screenFrameShot(const juce::String& path, float scale) {
    juce::String error;
    const auto frame = captureScreenFrame(scale, error);
    if (!frame)
        return StepResult::failed(error);
    const juce::File file(path);
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream stream(file);
    if (!stream.openedOk() || !juce::PNGImageFormat().writeImageToStream(frame->image, stream))
        return StepResult::failed("could not write " + path);
    return StepResult::done(describeScreenFrame(*frame, path));
}

StepResult cmdScreenshot(const juce::var& args, Scratch&, int) {
    if (args.getProperty("id", {}).toString() == "screen") {
        const auto screenPath = args.getProperty("path", {}).toString();
        if (screenPath.isEmpty() || !juce::File::isAbsolutePath(screenPath))
            return StepResult::failed("\"path\" must be an absolute file path");
        const float screenScale =
            args.hasProperty("scale") ? static_cast<float>(static_cast<double>(args["scale"])) : 1.0f;
        return screenFrameShot(screenPath, screenScale);
    }
    const auto found = findComponent(args.hasProperty("id") ? args["id"].toString() : juce::String("window"));
    if (found.component == nullptr)
        return StepResult::failed(found.error);
    const auto path = args.getProperty("path", {}).toString();
    if (path.isEmpty() || !juce::File::isAbsolutePath(path))
        return StepResult::failed("\"path\" must be an absolute file path");
    const float scale = args.hasProperty("scale") ? static_cast<float>(static_cast<double>(args["scale"])) : 1.0f;
    const ScopedOffscreenPaint offscreen; // not what the screen shows: the presented frame ignores it
    const auto image = found.component->createComponentSnapshot(found.component->getLocalBounds(), true, scale);
    if (!image.isValid())
        return StepResult::failed("the component has no size to capture");
    const juce::File file(path);
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream stream(file);
    if (!stream.openedOk() || !juce::PNGImageFormat().writeImageToStream(image, stream))
        return StepResult::failed("could not write " + path);
    return StepResult::done(object({{"path", path}, {"width", image.getWidth()}, {"height", image.getHeight()}}));
}

StepResult cmdOpenProject(const juce::var& args, Scratch& s, int attempt) {
    const juce::File bundle(args.getProperty("path", {}).toString());
    const auto expected = bundle.getFileNameWithoutExtension();
    auto* mc = mainComponent();
    if (mc == nullptr)
        return StepResult::failed("no main window");
    if (attempt == 0) {
        if (!ProjectBundle::isBundle(bundle))
            return StepResult::failed("not a project bundle: " + bundle.getFullPathName());
        if (mc->isProjectDirty())
            return StepResult::failed("the open project has unsaved changes; opening would ask first");
        if (ProjectBundle::hasAutosave(bundle))
            return StepResult::failed("the project has an autosave sidecar; opening would ask first");
        mc->openProjectFromCommandLine(bundle);
    }
    juce::ignoreUnused(s);
    return mc->getCurrentPatchName() == expected ? StepResult::done(object({{"name", expected}}))
                                                 : StepResult::pending();
}

// What the launch-time "Open without it" answer does (Main.cpp), minus the dialog an automation launch never shows:
// the named plugin is switched off for the next project load only (ScopedClearSkips ends it with that load).
StepResult cmdSkipPluginForNextLoad(const juce::var& args, Scratch&, int) {
    const auto name = args.getProperty("name", {}).toString();
    if (name.isEmpty())
        return StepResult::failed("skipPluginForNextLoad needs the plugin's name");
    synth::HostedPluginBackend::getDefault().skipPluginForNextLoad(name, args.getProperty("bundlePath", {}).toString());
    return StepResult::done(object({{"name", name}}));
}

// What the Mac going to sleep does to the hosted plugins, minus the OS notification (see HostedPluginSleepGuard).
StepResult cmdSystemWillSleep(const juce::var&, Scratch&, int) {
    auto* mc = mainComponent();
    auto* guard = mc != nullptr ? mc->getPluginSleepGuard() : nullptr;
    if (guard == nullptr)
        return StepResult::failed("no plugin sleep guard (not the real app window)");
    return StepResult::done(object({{"suspended", guard->systemWillSleep()}}));
}

// What the Mac waking does: the reload runs after `delayMs` (default the real wake delay, 0 = at once).
StepResult cmdSystemDidWake(const juce::var& args, Scratch&, int) {
    auto* mc = mainComponent();
    auto* guard = mc != nullptr ? mc->getPluginSleepGuard() : nullptr;
    if (guard == nullptr)
        return StepResult::failed("no plugin sleep guard (not the real app window)");
    const int delayMs = args.hasProperty("delayMs") ? static_cast<int>(args["delayMs"]) : guard->getWakeDelayMs();
    const int realDelayMs = guard->getWakeDelayMs();
    guard->setWakeDelayMs(delayMs);
    guard->systemDidWake();
    guard->setWakeDelayMs(realDelayMs);
    return StepResult::done(object({{"asleep", guard->getAsleepCount()}}));
}

StepResult cmdSaveProject(const juce::var& args, Scratch&, int) {
    const juce::File bundle(args.getProperty("path", {}).toString());
    auto* mc = mainComponent();
    if (mc == nullptr)
        return StepResult::failed("no main window");
    if (!bundle.hasFileExtension(".agsproj"))
        return StepResult::failed("not a project bundle path: " + bundle.getFullPathName());
    if (args["chat"]) { // the open conversation goes with it (docs/ai/history.md#a-chat-inside-a-project)
        int messages = 0;
        const auto problem = MainComponentReviewChat::save(*mc, bundle, messages);
        return problem.isEmpty()
                   ? StepResult::done(object({{"path", bundle.getFullPathName()}, {"messages", messages}}))
                   : StepResult::failed(problem);
    }
    return mc->saveProjectForTest(bundle) ? StepResult::done(object({{"path", bundle.getFullPathName()}}))
                                          : StepResult::failed("could not save " + bundle.getFullPathName());
}

// What picking a file in the snippet Export... and Import... dialogs does, without the dialog: both answer `path`
// until the command is sent again with no path.
StepResult cmdSnippetFilePick(const juce::var& args, Scratch&, int) {
    auto* mc = mainComponent();
    if (mc == nullptr)
        return StepResult::failed("no main window");
    const juce::String path = args.getProperty("path", {}).toString();
    if (path.isEmpty()) {
        synth::snippetShareSeams() = {};
        return StepResult::done(object({{"path", juce::String()}}));
    }
    const juce::File file(path);
    synth::snippetShareSeams().exportPrompt = [file](const juce::String&,
                                                     std::function<void(const juce::File&)> onFile) { onFile(file); };
    synth::snippetShareSeams().importPrompt = [file](std::function<void(const juce::File&)> onFile) { onFile(file); };
    return StepResult::done(object({{"path", file.getFullPathName()}}));
}

// What picking a file in the Knowledge card's Import... dialog does, without the dialog: it answers `path` until the
// command is sent again with no path.
StepResult cmdKnowledgeFilePick(const juce::var& args, Scratch&, int) {
    const juce::String path = args.getProperty("path", {}).toString();
    synth::ui::knowledgeImportSeams() = {};
    if (path.isEmpty())
        return StepResult::done(object({{"path", juce::String()}}));
    const juce::File file(path);
    synth::ui::knowledgeImportSeams().prompt = [file](std::function<void(const juce::File&)> onFile) { onFile(file); };
    return StepResult::done(object({{"path", file.getFullPathName()}}));
}

StepResult cmdWaitForIdle(const juce::var& args, Scratch& s, int attempt) {
    const double timeoutMs = args.hasProperty("timeoutMs") ? static_cast<double>(args["timeoutMs"]) : 5000.0;
    const double settleMs = args.hasProperty("settleMs") ? static_cast<double>(args["settleMs"]) : 100.0;
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (attempt == 0) {
        s.vars->setProperty("start", now);
        s.vars->setProperty("quietSince", now);
    }
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent(i))
            if (auto* peer = top->getPeer())
                peer->performAnyPendingRepaintsNow();
    if (desktop.getAnimator().isAnimating())
        s.vars->setProperty("quietSince", now);
    if (now - static_cast<double>(s.vars->getProperty("quietSince")) >= settleMs && attempt >= 3)
        return StepResult::done(object({{"waitedMs", now - static_cast<double>(s.vars->getProperty("start"))}}));
    if (now - static_cast<double>(s.vars->getProperty("start")) > timeoutMs)
        return StepResult::failed("not idle after " + juce::String(timeoutMs) + " ms");
    return StepResult::pending();
}

bool writePng(const juce::Image& image, const juce::File& file) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream stream(file);
    return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
}

StepResult cmdTrackPresentedFrame(const juce::var& args, Scratch&, int) {
    auto& frame = PresentedFrame::shared();
    if (static_cast<bool>(args.getProperty("stop", false))) {
        frame.stop();
        return StepResult::done(object({{"following", false}}));
    }
    auto* window = findMainWindow();
    if (window == nullptr)
        return StepResult::failed("no main window");
    frame.start(*window);
    return StepResult::done(
        object({{"following", true}, {"width", frame.image().getWidth()}, {"height", frame.image().getHeight()}}));
}

// Compared again every 50 ms until the frame equals a full repaint, so paints still on their way (a fade, a glide, a
// blinking caret) settle first; whatever still differs after `settleMs` is a stale pixel.
StepResult cmdCheckStalePixels(const juce::var& args, Scratch& s, int attempt) {
    auto* window = findMainWindow();
    if (window == nullptr || !PresentedFrame::shared().isFollowing(*window))
        return StepResult::failed("not following the window: send trackPresentedFrame first");
    const double settleMs = args.hasProperty("settleMs") ? static_cast<double>(args["settleMs"]) : 1500.0;
    const int tolerance = static_cast<int>(args.getProperty("tolerance", kStaleTolerance));
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (attempt == 0)
        s.vars->setProperty("start", now);
    else if (now - static_cast<double>(s.vars->getProperty("compared")) < 50.0)
        return StepResult::pending();
    s.vars->setProperty("compared", now);
    juce::RectangleList<int> ignore;
    if (const auto* ids = args.getProperty("ignore", {}).getArray())
        for (const auto& id : *ids)
            if (const auto found = findComponent(id.toString()); found.component != nullptr)
                ignore.add(window->getLocalArea(found.component, found.component->getLocalBounds()));
    auto& frame = PresentedFrame::shared();
    const auto presented = frame.image().createCopy();
    const auto difference = frame.compareWithFullRepaint(ignore, tolerance);
    const double waited = now - static_cast<double>(s.vars->getProperty("start"));
    if (difference.pixels == 0) {
        const auto counts = frame.takePaintCounts();
        return StepResult::done(object({{"differing", 0},
                                        {"waitedMs", waited},
                                        {"paints", counts.paints},
                                        {"wholeWindowPaints", counts.wholeWindow}}));
    }
    if (waited < settleMs)
        return StepResult::pending();
    const auto b = difference.bounds;
    juce::String message = juce::String(difference.pixels) + " pixels differ from a full repaint, in x " +
                           juce::String(b.getX()) + " y " + juce::String(b.getY()) + " w " +
                           juce::String(b.getWidth()) + " h " + juce::String(b.getHeight());
    const auto dir = args.getProperty("dir", {}).toString();
    if (dir.isNotEmpty() && juce::File::isAbsolutePath(dir)) {
        const juce::File folder(dir);
        writePng(presented, folder.getChildFile("presented.png"));
        writePng(difference.fullRepaint, folder.getChildFile("full-repaint.png"));
        writePng(PresentedFrame::markDifferences(presented, difference.fullRepaint, ignore, tolerance),
                 folder.getChildFile("differences.png"));
        message << " (presented.png, full-repaint.png, differences.png in " << dir << ")";
    }
    frame.start(*window); // the next check starts from what a full repaint shows
    return StepResult::failed(message);
}

// Film slow motion: every animation that starts afterwards runs `factor` times longer (1 to 20; 1 restores real time),
// so a recorder taking a frame every 90-180 ms can film a 160 ms fade.
StepResult cmdSlowMotion(const juce::var& args, Scratch&, int) {
    if (!args.hasProperty("factor") ||
        !(args["factor"].isInt() || args["factor"].isInt64() || args["factor"].isDouble()))
        return StepResult::failed("slowMotion needs a numeric \"factor\" (1 to 20)");
    synth::ui::setMotionFilmScale(static_cast<float>(static_cast<double>(args["factor"])));
    return StepResult::done(object({{"factor", synth::ui::motionFilmScale()}}));
}

StepResult cmdQuit(const juce::var&, Scratch&, int) {
    // After the reply has gone out: quit() only stops the dispatch loop, so the socket thread still writes it.
    juce::Timer::callAfterDelay(150, [] {
        if (auto* app = juce::JUCEApplicationBase::getInstance())
            app->quit();
    });
    return StepResult::done(object({{"quitting", true}}));
}

// What the native Quit menu item reaches (applicationShouldTerminate -> systemRequestedQuit), without the key: with
// unsaved changes the app asks first. After the reply, like quit.
StepResult cmdRequestQuit(const juce::var&, Scratch&, int) {
    juce::Timer::callAfterDelay(150, [] {
        if (auto* app = juce::JUCEApplicationBase::getInstance())
            app->systemRequestedQuit();
    });
    return StepResult::done(object({{"requested", true}}));
}

} // namespace

CommandTable CommandTable::standard() {
    CommandTable table;
    table.add("ping", {cmdPing});
    table.add("list", {cmdList});
    table.add("click", {cmdClick});
    table.add("wheel", {cmdWheel});
    table.add("magnify", {cmdMagnify});
    table.add("hover", {cmdHover});
    table.add("resizeWindow", {cmdResizeWindow});
    table.add("mouseDown", {cmdMouseDown});
    table.add("mouseMoveHeld", {cmdMouseMoveHeld});
    table.add("mouseUp", {cmdMouseUp});
    table.add("drag", {cmdDrag});
    table.add("key", {cmdKey});
    table.add("keyDown", {cmdKeyDown});
    table.add("keyUp", {cmdKeyUp});
    table.add("holdModifiers", {cmdHoldModifiers});
    table.add("getState", {cmdGetState});
    table.add("screenshot", {cmdScreenshot});
    table.add("openProject", {cmdOpenProject});
    table.add("saveProject", {cmdSaveProject});
    table.add("snippetFilePick", {cmdSnippetFilePick});
    table.add("knowledgeFilePick", {cmdKnowledgeFilePick});
    table.add("skipPluginForNextLoad", {cmdSkipPluginForNextLoad});
    table.add("systemWillSleep", {cmdSystemWillSleep});
    table.add("systemDidWake", {cmdSystemDidWake});
    table.add("waitForIdle", {cmdWaitForIdle});
    table.add("trackPresentedFrame", {cmdTrackPresentedFrame});
    table.add("checkStalePixels", {cmdCheckStalePixels});
    registerPopWatchCommands(table);
    registerAudioDeviceCommands(table);
    registerAudioPumpCommands(table);
    registerMidiInjectCommands(table);
    registerAiAnswerCommands(table);
    registerFeedVisualCommands(table);
    registerFileDropCommands(table);
    table.add("slowMotion", {cmdSlowMotion});
    table.add("quit", {cmdQuit});
    table.add("requestQuit", {cmdRequestQuit});
    return table;
}

const CommandSpec* CommandTable::find(const juce::String& name) const {
    const auto it = commands_.find(name);
    return it == commands_.end() ? nullptr : &it->second;
}

juce::StringArray CommandTable::names() const {
    juce::StringArray out;
    for (const auto& entry : commands_)
        out.add(entry.first);
    return out;
}

} // namespace synth::testmode
