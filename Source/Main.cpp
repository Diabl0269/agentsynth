#include "AI/AccountService.h"
#include "AI/Mcp/McpPatchTools.h"
#include "AI/Mcp/McpServerController.h"
#include "AI/ReviewChatFile.h"
#include "AutomationLaunch.h"
#include "Branding.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/QuitRequest.h"
#include "MainComponent/WindowKeyForward.h"
#include "MainWindowPlacement.h"
#include "Plugin/Hosting/HostedPluginBackend.h"
#include "Plugin/Hosting/PluginCrashRecovery.h"
#include "Plugin/Hosting/PluginScanService.h"
#include "Project/ProjectCommandLine.h"
#include "SettingsMigration.h"
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManager/MacPeerDroppedKeyRelay.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Telemetry/UsageStatsChoice.h"
#include "TestMode/AutomationHiding.h"
#include "TestMode/TestModeLaunch.h"
#include "TestMode/TestModeParentWatch.h"
#include "TestMode/TestModePresentedFrame.h"
#include "UI/Layout/CanvasWindow/CanvasWindowController.h"
#include "UI/Layout/MainMenuTooltips.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include "UnhandledExceptionLog.h"
#include "UserSettings.h"
#include <JuceHeader.h>
#include <iostream>
#include <utility>

// True on every platform where JUCE's entry point is a plain main(argc, argv) — i.e. everything
// except a Windows GUI-subsystem build, whose WinMain gets no argv. See the entry point at the
// bottom of this file for what the difference costs.
#if JUCE_WINDOWS && !defined(_CONSOLE)
#define SYNTH_HAS_ARGV_MAIN 0
#else
#define SYNTH_HAS_ARGV_MAIN 1
#endif

namespace {

/** Writes the child scan's document where the parent's pipe reader will find it. Deliberately
 *  std::cout and not juce::Logger: the parent parses this, and the Logger is hijacked by the AI
 *  console in Debug builds. */
void emitPluginScanChildOutput(const juce::String& xml) {
    if (xml.isNotEmpty())
        std::cout << xml << std::endl;
    std::cout.flush();
}

} // namespace

class AppApplication : public juce::JUCEApplication {
public:
    AppApplication() {}

    const juce::String getApplicationName() override { return ProjectInfo::projectName; }
    const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String&) override {
#if !SYNTH_HAS_ARGV_MAIN
        // Windows GUI fallback for the out-of-process plugin scan. Everywhere else main()
        // below short-circuits before the app object is ever constructed; here JUCE owns WinMain and
        // this is the earliest hook there is, so the child pays for an app spin-up. It still creates
        // no window, no engine and no settings file — this runs before all of that.
        {
            juce::String scanXml;
            if (const auto exitCode = synth::runPluginScanChildMode(getCommandLineParameterArray(), scanXml,
                                                                    /*suppressCrashDialog=*/true)) {
                emitPluginScanChildOutput(scanXml);
                setApplicationReturnValue(*exitCode);
                quit();
                return;
            }
        }
#endif

        // Automation launches (--no-audio-device / --no-keychain) must never read the keychain, so
        // this runs before anything builds an AccountService.
        synth::applyKeychainPolicyForLaunch(getCommandLineParameterArray(),
                                            juce::SystemStats::getEnvironmentVariable(synth::kNoKeychainEnvVar, {}),
                                            juce::SystemStats::getEnvironmentVariable(synth::kNoAudioDeviceEnvVar, {}));

        // Only a release build records and sends usage statistics; must be allowed before the window is built.
#if AGENTSYNTH_RELEASE_BUILD
        synth::telemetry::allowUsageStatsSendingForProcess(true);
#endif

        // The fixed test account (no sign-in, no keychain) exists only in a build compiled with test mode, and must be
        // allowed before the window builds its AccountService.
#if AGENTSYNTH_AUTOMATION
        synth::AccountService::allowTestAccountForProcess(synth::isTestAccountLaunch(
            getCommandLineParameterArray(), juce::SystemStats::getEnvironmentVariable(synth::kTestAccountEnvVar, {})));
        // A project may bring the chat a reviewer should try, also when a person opens it without --automation.
        synth::reviewchat::allowForProcess(true);
        // A script-launched instance must not outlive its script. Watched from here, so a slow start is covered too.
        if (const auto parent = synth::automationParentPidFromArgs(getCommandLineParameterArray()))
            parentWatch_ = synth::testmode::watchParent(*parent);
#endif

        // An automation launch keeps its windows off the user's screen unless asked otherwise; this must run before
        // the first window exists.
#if AGENTSYNTH_AUTOMATION
        if (synth::isHiddenAutomationLaunch(getCommandLineParameterArray()))
            synth::testmode::hideAutomationWindows();
#endif

        // Hosted plugins write files relative to the working directory; keep that out of the
        // directory the app happened to be launched from.
        synth::enterPluginScratchDirectory();

        // An automation launch keeps all its settings and user data under its own directory (--settings-dir, else a
        // fresh temporary one); that directory is new, so there is nothing to migrate into it.
        if (synth::applySettingsDirForLaunch(getCommandLineParameterArray()).isEmpty())
            migrateLegacyUserData();

        // Apply default theme so the LnF is valid before any Component is created.
        // ThemeManager::initialise() (with appProperties) is called inside MainComponent,
        // which will restore the persisted theme and call applyTheme again.
        lookAndFeel.applyTheme(themeManager.getActiveTheme());
        juce::Desktop::getInstance().setDefaultLookAndFeel(&lookAndFeel);
        mainWindow.reset(new MainWindow(getApplicationName(), themeManager, lookAndFeel));
#if JUCE_MAC
        // JUCE's peer builds no key press for Ctrl+Shift+2 (NUL text); this relay hands it over.
        droppedKeyRelay_ = std::make_unique<synth::MacPeerDroppedKeyRelay>();
#endif

        // `Agent Synth.app/Contents/MacOS/Agent Synth my.agsproj` (or the OS opening a project with the app).
        // A path the OS hands over before this point waits in pendingProject_.
        if (const auto bundle = synth::projectBundleFromCommandLine(getCommandLineParameterArray()))
            pendingProject_ = *bundle;
        // A project named on the command line waits for the answer when the last run died inside a plugin.
        checkPreviousRun();
        if (!awaitingCrashChoice_ && pendingProject_ != juce::File())
            openProject(std::exchange(pendingProject_, juce::File()));

        startTestModeIfRequested();
        createAgentServer();
        schedulePlayIfRequested();
    }

    // CRITICAL ordering (spec section 7.1, constraint #1):
    // 1. Destroy all components (mainWindow = nullptr) FIRST.
    // 2. Then clear the default LnF pointer (setDefaultLookAndFeel(nullptr)).
    // 3. themeManager / lookAndFeel are data members declared BEFORE mainWindow,
    //    so they are destroyed AFTER mainWindow — they outlive the clear.
    void shutdown() override {
        // Dialogs launched async (Settings) are otherwise deleted by JUCE after this object is gone.
        synth::ui::deleteOpenModalDialogs();
        if (runSentinel_ != nullptr)
            runSentinel_->markCleanExit(); // reached on every normal quit; a crash never gets here
        testModeServer_ = nullptr;         // stop answering before the window it drives goes away
        agentServer_ = nullptr;            // and the agent server, before the AI service it drives
        mainWindow = nullptr;
        juce::Desktop::getInstance().setDefaultLookAndFeel(nullptr);
    }

    void systemRequestedQuit() override {
        synth::requestQuit(mainWindow != nullptr ? mainWindow->getContentComponent() : nullptr, [this] { quit(); });
    }

    // Reached through JUCE_CATCH_UNHANDLED_EXCEPTIONS (CMakeLists.txt) when an exception escapes a posted message,
    // a callAsync or the dispatch loop. Writes what() and the throw-site stack (recorded by the interposing
    // libAgentSynthThrowSite dylib, since this stack has already unwound) to the log and to
    // <user data>/logs/unhandled-exceptions.log, then aborts exactly as an uncaught exception did before: carrying on
    // could hide a corrupt document, and the run sentinel left behind lets the next launch say the last run ended
    // unexpectedly.
    void unhandledException(const std::exception* e, const juce::String& sourceFile, int lineNumber) override {
        synth::recordUnhandledException(synth::unhandledExceptionLogFile(), e, sourceFile, lineNumber);
        std::abort();
    }

    void anotherInstanceStarted(const juce::String& commandLine) override {
        if (const auto bundle = synth::projectBundleFromCommandLine(commandLine))
            openProject(*bundle);
    }

private:
    // `--automation <port>`: the local test-mode server (docs/development/test-mode.md). Compiled in only when
    // AGENTSYNTH_AUTOMATION is on; a packaged build says so and carries on as a normal launch.
    // `--play-after <seconds>` / `--stop-after <seconds>`: press Play / Stop that long after launch, through the same
    // commands the transport buttons run.
    void schedulePlayIfRequested() {
        const auto args = getCommandLineParameterArray();
        scheduleTransportCommand(synth::playAfterSecondsFromArgs(args), AppCommands::transportPlay);
        scheduleTransportCommand(synth::stopAfterSecondsFromArgs(args), AppCommands::transportStop);
    }

    void scheduleTransportCommand(std::optional<double> seconds, juce::CommandID command) {
        if (!seconds)
            return;
        juce::Timer::callAfterDelay((int)(*seconds * 1000.0), [this, command] {
            if (mainWindow != nullptr)
                if (auto* mc = dynamic_cast<MainComponent*>(mainWindow->getContentComponent()))
                    mc->getCommandManager().invokeDirectly(command, false);
        });
    }

    void startTestModeIfRequested() {
        const auto args = getCommandLineParameterArray();
        if (!synth::isAutomationLaunch(args))
            return;
#if AGENTSYNTH_AUTOMATION
        const auto port = synth::automationPortFromArgs(args);
        if (!port.has_value()) {
            std::cerr << "--automation needs a port number (0 picks a free one)" << std::endl;
            return;
        }
        synth::testmode::LaunchOptions options;
        options.port = *port;
        options.keepAnimations = args.contains(synth::kAutomationMotionFlag);
        if (const auto info = synth::flagValueFromArgs(args, synth::kAutomationInfoFlag); info.isNotEmpty())
            options.infoFile = juce::File::getCurrentWorkingDirectory().getChildFile(info);
        juce::String error;
        testModeServer_ = synth::testmode::startForLaunch(options, error);
        if (testModeServer_ == nullptr)
            std::cerr << "test mode: " << error << std::endl;
#else
        juce::Logger::writeToLog("--automation is not available in this build (AGENTSYNTH_AUTOMATION is off)");
#endif
    }

    // The local agent server (docs/ai/mcp-server.md): made for every standalone launch so its Settings switch exists,
    // but it listens only when that switch was left on. Read from a second, read-only view of the settings file, which
    // never writes it (the window's own copy is the writer).
    void createAgentServer() {
        auto* mc = mainWindow != nullptr ? dynamic_cast<MainComponent*>(mainWindow->getContentComponent()) : nullptr;
        if (mc == nullptr)
            return;
        // The chat is the ask target: an agent's request goes through its own send, behind the second switch.
        auto tools = std::make_unique<synth::mcp::McpPatchTools>(
            mc->getAiService(), &mc->getAiChatComponent().agentAskTarget(),
            [this] { return agentServer_ != nullptr && agentServer_->isAgentAiAllowed(); });
        agentServer_ = std::make_unique<synth::mcp::McpServerController>(std::move(tools), getApplicationVersion());
        const juce::PropertiesFile settings(synth::userSettingsOptions());
        agentServer_->startIfEnabled(settings);
    }

    // Routes a bundle to the open window (guarded like any Open, so unsaved changes are asked about first), or
    // holds it until the window exists.
    void openProject(const juce::File& bundle) {
        if (mainWindow == nullptr || awaitingCrashChoice_) {
            pendingProject_ = bundle;
            return;
        }
        if (auto* mc = dynamic_cast<MainComponent*>(mainWindow->getContentComponent())) {
            mainWindow->toFront(!juce::ComponentPeer::hideWindowsForAutomation); // a hidden run never takes focus
            mc->openProjectFromCommandLine(bundle);
        }
    }

    // Looks at how the previous run ended (docs/architecture/plugin-layer.md, "When a plugin takes the app down"),
    // asks about it when there is something to say, and starts this run's sentinel. An automation launch keeps out
    // of it: its runs are killed on purpose and live in their own settings directory.
    void checkPreviousRun() {
        if (synth::isAutomationLaunch(getCommandLineParameterArray()))
            return;
        const auto stateDir = synth::userSettingsRootDirectory().getChildFile("run-state");
        const auto outcome = synth::inspectPreviousRun(stateDir, synth::defaultCrashReportsDirectory(),
                                                       synth::RunSentinel::processIsAlive);
        runSentinel_ = std::make_unique<synth::RunSentinel>(stateDir, synth::RunSentinel::currentProcessId());

        if (outcome.kind == synth::PreviousRunKind::CleanOrUnknown)
            return;

        // Async like every other question here (never a modal loop). The first button is the default (Return);
        // Escape and closing the window answer 0, the choice that changes nothing.
        auto options = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon);
        if (outcome.kind == synth::PreviousRunKind::Unexpected) {
            juce::AlertWindow::showAsync(options.withTitle("Agent Synth Quit Unexpectedly")
                                             .withMessage("Agent Synth quit unexpectedly last time.")
                                             .withButton("OK"),
                                         [](int) {});
            return;
        }

        juce::String message = "Agent Synth quit last time inside " + outcome.plugin.name +
                               ". Open your project without it? Its card then stays empty and says it is switched off, "
                               "and nothing is lost.";
        if (outcome.strikes > 1)
            message += " It has now been blamed " + juce::String(outcome.strikes) + " times.";
        awaitingCrashChoice_ = true;
        const auto plugin = outcome.plugin;
        juce::AlertWindow::showAsync(options.withTitle("Plugin Crash")
                                         .withMessage(message)
                                         .withButton("Open without it")
                                         .withButton("Open normally"),
                                     [this, plugin](int result) {
                                         // Two-button convention: the first button returns 1, the second and a
                                         // closed window 0.
                                         if (result == 1)
                                             synth::HostedPluginBackend::getDefault().skipPluginForNextLoad(
                                                 plugin.name, plugin.bundlePath);
                                         awaitingCrashChoice_ = false;
                                         if (pendingProject_ != juce::File())
                                             openProject(std::exchange(pendingProject_, juce::File()));
                                     });
    }

    // Must run before anything creates a juce::ApplicationProperties for kSettingsFolderName
    // (MainComponent's constructor does this) — otherwise JUCE creates an empty current-name
    // folder first, and migrateUserData's "already exists" guard skips the real migration.
    static void migrateLegacyUserData() {
        const auto options = synth::userSettingsOptions();

        // getDefaultFile() resolves the platform-specific settings file inside the
        // folderName directory; its grandparent is the directory that contains every
        // differently-named settings folder (past and present).
        const auto parentDir = options.getDefaultFile().getParentDirectory().getParentDirectory();

        juce::StringArray legacyNames;
        for (const auto* name : synth::branding::kLegacyFolderNames)
            legacyNames.add(name);

        const auto result = synth::migrateUserData(parentDir, synth::branding::kSettingsFolderName, legacyNames);
        if (result.migrated)
            juce::Logger::writeToLog("Migrated user settings from legacy folder \"" + result.fromName + "\" (" +
                                     juce::String(result.filesCopied) + " files)");
    }

    class MainWindow
        : public juce::DocumentWindow
        , public juce::MenuBarModel {
    public:
        MainWindow(juce::String name, synth::theme::ThemeManager& tm, synth::theme::AppLookAndFeel& lf)
            : DocumentWindow(name,
                             juce::Desktop::getInstance().getDefaultLookAndFeel().findColour(
                                 juce::ResizableWindow::backgroundColourId),
                             DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(tm, lf), true);
            if (auto* mc = dynamic_cast<MainComponent*>(getContentComponent())) {
                mc->onDocumentTitleChanged = [this](const juce::String& title) {
                    setName(title + " - " + JUCEApplication::getInstance()->getApplicationName());
                };
                // Seeds the title before any save/dirty event has fired — getCurrentPatchName()
                // starts as "Default", matching the window's pre-existing untitled state.
                mc->onDocumentTitleChanged(mc->getCurrentPatchName());

                // Kick off the eager background scan here — the real app's ONE call site —
                // rather than from MainComponent's own constructor, so every test and every plugin
                // editor that builds a MainComponent stays exactly as scan-free as before. Posting
                // the child processes happens on PluginScanService's own background thread; this
                // call itself only flips an atomic and (at most) spawns that thread, so it is not on
                // this window's construction critical path.
                if (!synth::isAutomationLaunch(JUCEApplication::getCommandLineParameterArray()))
                    mc->maybeStartEagerPluginScan();

                // Test mode needs the sleep guard too (its systemWillSleep/systemDidWake commands drive it), so
                // this sits outside the automation check. Only here: a MainComponent built by a test gets no
                // watcher, so a real sleep during a test run cannot reach it.
                mc->startPluginSleepWatch();

                // This is the real app's ONE construction site for MainComponent
                // (every test builds one directly and never reaches here) — opt both detach hosts
                // into actually creating a native window on detach. See
                // DetachablePanelHost::setCreatesNativeWindows()'s doc comment.
                mc->getBottomDock().getTimelineHost().setCreatesNativeWindows(true);
                mc->getBottomDock().getMixerHost().setCreatesNativeWindows(true);
                mc->getBottomDock().getMidiRemoteHost().setCreatesNativeWindows(true);
                mc->getCanvasWindow().setCreatesNativeWindows(true);

                // Same reasoning, for the hosted-plugin "Open Editor" window. See
                // HostedPluginWindowManager::setCreatesNativeWindows()'s doc comment.
                mc->getPluginWindowManager().setCreatesNativeWindows(true);
            }

#if JUCE_IOS || JUCE_ANDROID
            setFullScreen(true);
#else
            setResizable(true, true);
            // Hard platform floor on the DocumentWindow (the Metrics::minWindowWidth token
            // drives layout math only; this is the actual minimum the OS will allow).
            setResizeLimits(480, 400, 8192, 8192);
            synth::sizeAndCentreWindow(*this, 1600, 900); // no main display: size only (centreWithSize would crash)
#endif

#if JUCE_MAC
            setMacMainMenu(this);
            // The system menu can show a hint on hover; JUCE sets none (UI/Layout/MainMenuTooltips.h).
            if (auto* mc = dynamic_cast<MainComponent*>(getContentComponent()))
                synth::ui::installMainMenuTooltips(synth::ui::collectCommandTooltips(mc->getCommandManager()));
#else
            setMenuBar(this);
#endif
            setVisible(true);
        }

        ~MainWindow() override {
#if JUCE_MAC
            setMacMainMenu(nullptr);
#else
            setMenuBar(nullptr);
#endif
        }

        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }

        // The clip here is the area the peer is painting: the test mode's stale-pixel check follows it.
        void paintOverChildren(juce::Graphics& g) override {
            DocumentWindow::paintOverChildren(g);
            synth::testmode::notePresentedPaint(*this, g);
        }

        // With nothing focused (right after launch, or once an in-place editor closes) a key lands on this window,
        // not on a component under MainComponent; forward it so Cmd+N and the like still run.
        bool keyPressed(const juce::KeyPress& key) override {
            return synth::forwardWindowKeyToMainComponent(getContentComponent(), key);
        }

        juce::StringArray getMenuBarNames() override { return {"File", "Edit", "Help"}; }

        juce::PopupMenu getMenuForIndex(int menuIndex, const juce::String&) override {
            juce::PopupMenu menu;
            if (auto* mc = dynamic_cast<MainComponent*>(getContentComponent())) {
                auto& cm = mc->getCommandManager();
                if (menuIndex == 0) {
                    menu.addCommandItem(&cm, AppCommands::newPatch);
                    menu.addCommandItem(&cm, AppCommands::newFromTemplate);
                    menu.addSeparator();
                    menu.addCommandItem(&cm, AppCommands::savePreset);
                    menu.addCommandItem(&cm, AppCommands::saveProjectAs);
                    menu.addCommandItem(&cm, AppCommands::saveProjectAsTemplate);
                    menu.addSeparator();
                    menu.addCommandItem(&cm, AppCommands::exportPatchOnly);
                    menu.addCommandItem(&cm, AppCommands::exportAudio);
                    menu.addCommandItem(&cm, AppCommands::exportStems);
                    menu.addCommandItem(&cm, AppCommands::exportMidi);
                    menu.addCommandItem(&cm, AppCommands::importMidi);
                    menu.addCommandItem(&cm, AppCommands::collectAndArchive);
                    menu.addSeparator();
                    // Project and patch open as separate menu items - Open Project (.agsproj
                    // bundle, the rebindable Cmd+O) and Open Patch (.json preset, menu-only). addCommandItem
                    // pulls each label + keypress from getCommandInfo.
                    menu.addCommandItem(&cm, AppCommands::openProject);
                    menu.addCommandItem(&cm, AppCommands::openPreset);
                    menu.addSeparator();
                    menu.addCommandItem(&cm, AppCommands::openSettings);
                } else if (menuIndex == 1) {
                    menu.addCommandItem(&cm, AppCommands::undo);
                    menu.addCommandItem(&cm, AppCommands::redo);
                    menu.addCommandItem(&cm, AppCommands::toggleUndoHistory);
                } else if (menuIndex == 2) {
                    menu.addCommandItem(&cm, AppCommands::showWelcomeScreen);
                    menu.addCommandItem(&cm, AppCommands::whatsNew);
#if JUCE_MAC || JUCE_WINDOWS
                    menu.addSeparator();
                    menu.addCommandItem(&cm, AppCommands::checkForUpdates);
#endif
                    menu.addSeparator();
                    menu.addCommandItem(&cm, AppCommands::contribute);
                    menu.addCommandItem(&cm, AppCommands::joinDiscord);
                }
            }
            return menu;
        }

        void menuItemSelected(int, int) override {}

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
    };

private:
    // Declaration order matters: themeManager and lookAndFeel are declared BEFORE mainWindow
    // so they are constructed first and destroyed LAST (after mainWindow). This guarantees
    // the LnF object outlives every Component — the classic JUCE shutdown-crash guard.
    // First, so it is destroyed last: its forced exit stays armed while shutdown() and the other members wind down.
    std::unique_ptr<synth::testmode::ParentWatch> parentWatch_;
    synth::theme::ThemeManager themeManager;
    synth::theme::AppLookAndFeel lookAndFeel;
    std::unique_ptr<MainWindow> mainWindow;
#if JUCE_MAC
    std::unique_ptr<synth::MacPeerDroppedKeyRelay> droppedKeyRelay_;
#endif
    std::unique_ptr<synth::testmode::TestModeServer> testModeServer_;
    std::unique_ptr<synth::mcp::McpServerController> agentServer_; // the standalone app only: a plugin never listens
    std::unique_ptr<synth::RunSentinel> runSentinel_;              // present from launch until a clean quit
    bool awaitingCrashChoice_ = false;                             // the "quit inside a plugin" question is open
    juce::File pendingProject_; // a project the OS handed over before the window existed
};

//==============================================================================
// Entry point.
//
// Hand-rolled rather than START_JUCE_APPLICATION so the out-of-process plugin scan can be
// intercepted BEFORE the app object exists. A scan launches this binary once per candidate plugin;
// if each of those spun up a JUCEApplication first, macOS would bounce a Dock icon per plugin and
// every child would pay for an NSApplication it never uses. The macro's two halves are used
// verbatim — this differs from it only in the `if` below.
//
// Windows GUI builds have no argv here, so they keep the macro's WinMain and intercept at the top of
// initialise() instead (see SYNTH_HAS_ARGV_MAIN above).
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wmissing-prototypes")
JUCE_CREATE_APPLICATION_DEFINE(AppApplication)

#if SYNTH_HAS_ARGV_MAIN
int main(int argc, char* argv[]) {
    juce::StringArray args;
    for (int i = 0; i < argc; ++i)
        args.add(juce::String::fromUTF8(argv[i]));

    juce::String scanXml;
    if (const auto exitCode = synth::runPluginScanChildMode(args, scanXml, /*suppressCrashDialog=*/true)) {
        emitPluginScanChildOutput(scanXml);
        return *exitCode;
    }

    juce::JUCEApplicationBase::createInstance = &juce_CreateApplication;
    return juce::JUCEApplicationBase::main(argc, (const char**)argv);
}
#else
JUCE_MAIN_FUNCTION_DEFINITION
#endif
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
