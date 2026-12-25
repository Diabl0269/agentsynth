#include "PluginScanService.h"
#include "PluginScanCrashGuard.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#if JUCE_MAC || JUCE_LINUX
#include <unistd.h>
#endif

namespace synth {

//==============================================================================
// Construction
//==============================================================================

PluginScanService::PluginScanService()
    : childLauncher_(&PluginScanService::launchScanChildProcess)
    , candidateSource_(&PluginScanService::defaultCandidatesForFormat) {}

PluginScanService::~PluginScanService() {
    alive_->store(false);
    cancelScan();
}

//==============================================================================
// The list
//==============================================================================

std::optional<juce::PluginDescription> PluginScanService::resolve(const PluginIdentity& identity) const {
    if (!identity.isValid())
        return std::nullopt;

    const std::lock_guard<std::mutex> lock(mutex_);
    const auto types = knownPlugins_.getTypes();

    // 1. format + uid, and only when it is UNAMBIGUOUS. Two entries sharing a uid (VST3 shells, and
    //    some vendors' families) mean the uid is not actually identifying anything here, so fall
    //    through to the name rather than guessing between plugins the user can tell apart.
    if (identity.uid != 0) {
        const juce::PluginDescription* match = nullptr;
        int matches = 0;
        for (const auto& candidate : types) {
            if (candidate.pluginFormatName == identity.format && candidate.uniqueId == identity.uid) {
                match = &candidate;
                ++matches;
            }
        }
        if (matches == 1)
            return *match;
    }

    // 2. format + exact name.
    if (identity.name.isNotEmpty()) {
        const juce::PluginDescription* match = nullptr;
        int matches = 0;
        for (const auto& candidate : types) {
            if (candidate.pluginFormatName == identity.format && candidate.name == identity.name) {
                match = &candidate;
                ++matches;
            }
        }
        if (matches == 1)
            return *match;
    }

    // 3. Nothing we can name confidently.
    return std::nullopt;
}

std::vector<juce::PluginDescription> PluginScanService::getKnownPlugins() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto types = knownPlugins_.getTypes();
    return std::vector<juce::PluginDescription>(types.begin(), types.end());
}

int PluginScanService::getNumKnownPlugins() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return knownPlugins_.getNumTypes();
}

std::vector<PluginIdentity> PluginScanService::getKnownPluginIdentities() const {
    auto descriptions = getKnownPlugins();

    std::vector<PluginIdentity> identities;
    identities.reserve(descriptions.size());
    for (const auto& description : descriptions)
        identities.push_back(PluginIdentity::fromDescription(description));

    std::sort(identities.begin(), identities.end(), [](const PluginIdentity& a, const PluginIdentity& b) {
        const int byName = a.name.compareIgnoreCase(b.name);
        return byName != 0 ? byName < 0 : a.format < b.format;
    });
    return identities;
}

juce::StringArray PluginScanService::getBlacklist() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return knownPlugins_.getBlacklistedFiles();
}

void PluginScanService::clearBlacklist() {
    const std::lock_guard<std::mutex> lock(mutex_);
    knownPlugins_.clearBlacklistedFiles();
}

void PluginScanService::clear() {
    const std::lock_guard<std::mutex> lock(mutex_);
    knownPlugins_.clear();
    knownPlugins_.clearBlacklistedFiles();
}

//==============================================================================
// Persistence
//==============================================================================

std::unique_ptr<juce::XmlElement> PluginScanService::toXml() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return knownPlugins_.createXml();
}

void PluginScanService::loadFromXml(const juce::XmlElement& xml) {
    const std::lock_guard<std::mutex> lock(mutex_);
    knownPlugins_.recreateFromXml(xml);
}

//==============================================================================
// Seams
//==============================================================================

void PluginScanService::setChildLauncher(ChildLauncher launcher) {
    CancellableChildLauncher adapted;
    if (launcher)
        adapted = [plain = std::move(launcher)](const juce::String& formatName, const juce::String& fileOrIdentifier,
                                                int timeoutMs, juce::String& xmlOut, const CancelCheck&) {
            return plain(formatName, fileOrIdentifier, timeoutMs, xmlOut);
        };
    setChildLauncher(std::move(adapted));
}

void PluginScanService::setChildLauncher(CancellableChildLauncher launcher) {
    const std::lock_guard<std::mutex> lock(mutex_);
    childLauncher_ =
        launcher ? std::move(launcher) : CancellableChildLauncher(&PluginScanService::launchScanChildProcess);
}

void PluginScanService::setCandidateSource(CandidateSource source) {
    const std::lock_guard<std::mutex> lock(mutex_);
    candidateSource_ = source ? std::move(source) : CandidateSource(&PluginScanService::defaultCandidatesForFormat);
}

void PluginScanService::setScanTimeoutMs(int timeoutMs) {
    const std::lock_guard<std::mutex> lock(mutex_);
    scanTimeoutMs_ = juce::jmax(1, timeoutMs);
}

int PluginScanService::getScanTimeoutMs() const noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    return scanTimeoutMs_;
}

//==============================================================================
// Listeners
//==============================================================================

void PluginScanService::addListener(Listener* listener) {
    if (listener == nullptr)
        return;
    const std::lock_guard<std::mutex> lock(mutex_);
    if (std::find(listeners_.begin(), listeners_.end(), listener) == listeners_.end())
        listeners_.push_back(listener);
}

void PluginScanService::removeListener(Listener* listener) {
    const std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove(listeners_.begin(), listeners_.end(), listener), listeners_.end());
}

void PluginScanService::notifyListeners(const Result& result) {
    postToMessageThread([this, result] {
        // Snapshot under lock: a listener's own pluginScanCompleted may call removeListener (on
        // itself, or on another listener it owns), which must not invalidate this loop.
        std::vector<Listener*> snapshot;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            snapshot = listeners_;
        }
        for (auto* listener : snapshot)
            if (listener != nullptr)
                listener->pluginScanCompleted(result);
    });
}

//==============================================================================
// Scanning
//==============================================================================

void PluginScanService::postToMessageThread(std::function<void()> fn) {
    if (fn == nullptr)
        return;

    juce::MessageManager::callAsync([alive = alive_, fn = std::move(fn)] {
        if (alive->load())
            fn();
    });
}

bool PluginScanService::ensureScanned(const juce::StringArray& formatNames, ProgressFn progress) {
    // First caller wins; every later one (concurrent with that scan, or long after it finished) is
    // absorbed here rather than starting a second scan — see the class comment.
    if (ensureScanRequested_.exchange(true))
        return false;
    // skipAlreadyKnown=true: this runs unprompted (at startup, or on whatever consumer happens to
    // ask first), so it must not pay a child-process launch for every plugin already in the
    // persisted-and-loaded list — only for whatever is newly installed since the list was saved.
    // The manual "Scan for plugins..." row calls scanAsync() directly and keeps the old
    // always-reprobe-everything default, which is the whole point of a user-requested rescan.
    scanAsync(formatNames, std::move(progress), nullptr, /* skipAlreadyKnown */ true);
    return true;
}

void PluginScanService::scanAsync(const juce::StringArray& formatNames, ProgressFn progress, CompletionFn completion,
                                  bool skipAlreadyKnown) {
    if (scanning_.exchange(true)) {
        // Already scanning. Report a no-op completion rather than silently dropping the request:
        // a caller that put the UI into a "scanning" state needs its callback either way.
        if (completion != nullptr) {
            Result result;
            result.cancelled = true;
            postToMessageThread([completion, result] { completion(result); });
        }
        return;
    }

    // The previous scan's thread has finished (scanning_ was false) but may not be joined yet.
    if (scanThread_.joinable())
        scanThread_.join();

    cancelRequested_.store(false);

    scanThread_ = std::thread([this, formatNames, progress = std::move(progress), completion = std::move(completion),
                               skipAlreadyKnown]() mutable {
        runScan(formatNames, std::move(progress), std::move(completion), skipAlreadyKnown);
    });
}

void PluginScanService::runScan(juce::StringArray formatNames, ProgressFn progress, CompletionFn completion,
                                bool skipAlreadyKnown) {
    // Snapshot the seams once: they are message-thread state and must not be read per candidate.
    CancellableChildLauncher launcher;
    CandidateSource candidateSource;
    int timeoutMs = kDefaultScanTimeoutMs;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        launcher = childLauncher_;
        candidateSource = candidateSource_;
        timeoutMs = scanTimeoutMs_;
    }

    // Enumerate everything up front so `total` is fixed and progress is monotonic — a bar that grows
    // its own maximum halfway through reads as the scan going backwards.
    struct Candidate {
        juce::String format;
        juce::String fileOrIdentifier;
    };
    std::vector<Candidate> candidates;
    for (const auto& formatName : formatNames) {
        if (cancelRequested_.load())
            break;
        if (candidateSource == nullptr)
            continue;
        for (const auto& fileOrIdentifier : candidateSource(formatName))
            candidates.push_back({formatName, fileOrIdentifier});
    }

    Result result;
    result.total = (int)candidates.size();

    int scanned = 0;
    for (const auto& candidate : candidates) {
        if (cancelRequested_.load()) {
            result.cancelled = true;
            break;
        }

        ++scanned;
        if (progress != nullptr) {
            const int total = result.total;
            const auto what = candidate.fileOrIdentifier;
            postToMessageThread([progress, what, scanned, total] { progress(what, scanned, total); });
        }

        bool alreadyKnown = false;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (knownPlugins_.getBlacklistedFiles().contains(candidate.fileOrIdentifier)) {
                // Never launched again: the last scan of this file took a process down with it, and
                // repeating that every launch is how a scan turns into an unrecoverable crash loop.
                ++result.skipped;
                continue;
            }
            if (skipAlreadyKnown) {
                for (const auto& known : knownPlugins_.getTypes()) {
                    if (known.pluginFormatName == candidate.format &&
                        known.fileOrIdentifier == candidate.fileOrIdentifier) {
                        alreadyKnown = true;
                        break;
                    }
                }
            }
        }
        if (alreadyKnown) {
            // The eager/ensureScanned path only — never launched again for a plugin the list
            // already has, so a warm launch costs a child process per NEWLY installed plugin, not
            // per plugin on the machine. A rescan the user explicitly asks for (scanAsync's default,
            // skipAlreadyKnown=false) still re-probes this, e.g. to notice an in-place update.
            ++result.reused;
            continue;
        }

        juce::String xmlText;
        const bool ok = launcher != nullptr && launcher(candidate.format, candidate.fileOrIdentifier, timeoutMs,
                                                        xmlText, [this] { return cancelRequested_.load(); });
        if (!ok && cancelRequested_.load()) {
            // We gave up on it, it did not fail: blacklisting it would lose a good plugin for good.
            result.cancelled = true;
            break;
        }
        const XmlFold fold = ok ? addTypesFromXml(xmlText) : XmlFold{};

        // A crash, a timeout, a non-zero exit and "ran fine but described nothing" all land here and
        // are all treated the same: the file sits in a plugin folder and is not a plugin we can host,
        // so probing it again every launch costs a process and buys nothing.
        // NOTE: `parsed`, not `added` — a rescan of an already-known plugin legitimately adds zero.
        if (!ok || fold.parsed == 0) {
            const std::lock_guard<std::mutex> lock(mutex_);
            knownPlugins_.addToBlacklist(candidate.fileOrIdentifier);
            ++result.failed;
            continue;
        }

        result.added += fold.added;
    }

    scanning_.store(false, std::memory_order_release);

    if (completion != nullptr)
        postToMessageThread([completion, result] { completion(result); });
    // Every registered Listener hears about a real scan finishing, regardless of which
    // caller's completion (if any) is also firing above — this is what lets a consumer that never
    // triggered the scan itself (a picker opened after the sidebar already asked) find out.
    notifyListeners(result);
}

void PluginScanService::cancelScan() {
    cancelRequested_.store(true);
    if (scanThread_.joinable())
        scanThread_.join();
    scanning_.store(false, std::memory_order_release);
    cancelRequested_.store(false);
}

PluginScanService::XmlFold PluginScanService::addTypesFromXml(const juce::String& xmlText) {
    XmlFold fold;

    auto xml = juce::parseXML(xmlText);
    if (xml == nullptr)
        return fold;

    juce::KnownPluginList parsed;
    if (xml->hasTagName("PLUGIN")) {
        // A bare description element — accepted so a launcher does not have to wrap a single result.
        juce::PluginDescription description;
        if (!description.loadFromXml(*xml))
            return fold;
        parsed.addType(description);
    } else {
        parsed.recreateFromXml(*xml);
    }

    const std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& description : parsed.getTypes()) {
        ++fold.parsed;
        if (knownPlugins_.addType(description))
            ++fold.added;
    }
    return fold;
}

//==============================================================================
// The default seams
//==============================================================================

bool PluginScanService::isValidScanToken(const juce::String& token) {
    return token.isNotEmpty() && token.containsOnly("0123456789abcdefABCDEF");
}

juce::String PluginScanService::childXmlBeginMarker(const juce::String& token) {
    return isValidScanToken(token) ? juce::String(kChildXmlBeginPrefix) + token + ">>>" : juce::String();
}

juce::String PluginScanService::childXmlEndMarker(const juce::String& token) {
    return isValidScanToken(token) ? juce::String(kChildXmlEndPrefix) + token + ">>>" : juce::String();
}

juce::String PluginScanService::makeScanToken() { return juce::Uuid().toString(); }

juce::String PluginScanService::extractChildXml(const juce::String& processOutput, const juce::String& token) {
    const juce::String beginMarker = childXmlBeginMarker(token);
    const juce::String endMarker = childXmlEndMarker(token);
    if (beginMarker.isEmpty() || endMarker.isEmpty())
        return {};

    // LAST block, not the first: the plugin being scanned runs inside that child, so anything it
    // printed while loading came BEFORE the document the child prints on its way out.
    const int begin = processOutput.lastIndexOf(beginMarker);
    if (begin < 0)
        return {};

    const int bodyStart = begin + beginMarker.length();
    const int end = processOutput.indexOf(bodyStart, endMarker);
    if (end < 0)
        return {};

    return processOutput.substring(bodyStart, end).trim();
}

juce::StringArray PluginScanService::defaultCandidatesForFormat(const juce::String& formatName) {
    juce::AudioPluginFormatManager manager;
    addHostedPluginFormats(manager);

    for (auto* format : manager.getFormats()) {
        if (format == nullptr || format->getName() != formatName)
            continue;
        // AudioUnit returns an empty search path and enumerates through the OS instead; VST3 walks
        // the platform's plugin folders. `true` for asynchronous-instantiation plugins: refusing
        // them here would hide plugins we can in fact host.
        return format->searchPathsForPlugins(format->getDefaultLocationsToSearch(), /*recursive=*/true,
                                             /*allowPluginsWhichRequireAsynchronousInstantiation=*/true);
    }
    return {};
}

namespace {

/** A scan child and what it printed. Shared with the thread that reads it, which can outlive the launch: a process the
 *  plugin started inherits the pipe and may hold it open after the child is gone. */
struct ScanChild {
    juce::ChildProcess process;
    juce::String output; // written by the reader, readable once `finished` is true
    std::atomic<bool> finished{false};
};

} // namespace

// The scan thread only polls, so a deadline or a cancel is answered at once whatever holds the pipe. It is the one
// thread that signals and reaps the child, always in that order: a reaped pid may already be someone else's process.
bool PluginScanService::launchScanChildProcess(const juce::String& formatName, const juce::String& fileOrIdentifier,
                                               int timeoutMs, juce::String& xmlOut, const CancelCheck& isCancelled) {
    const auto executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    if (!executable.existsAsFile())
        return false;

    // Fresh per launch: the output we accept back has to be stamped with THIS token.
    const juce::String token = makeScanToken();

    juce::StringArray command;
    command.add(executable.getFullPathName());
    command.add(PluginScanService::kScanArgvFlag);
    command.add(formatName);
    command.add(fileOrIdentifier);
    command.add(token);

    auto child = std::make_shared<ScanChild>();
    // stdout only: a plugin's own stderr chatter stays on our stderr instead of being interleaved
    // into the document we are about to parse.
    if (!child->process.start(command, juce::ChildProcess::wantStdOut))
        return false;

    // Read as it comes, so a chatty plugin cannot deadlock by filling the pipe while we wait.
    std::thread([child] {
        child->output = child->process.readAllProcessOutput();
        child->finished.store(true, std::memory_order_release);
    }).detach();

    constexpr int kReapMs = 1000;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!child->finished.load(std::memory_order_acquire)) {
        if ((isCancelled != nullptr && isCancelled()) || std::chrono::steady_clock::now() >= deadline) {
            child->process.kill();
            child->process.waitForProcessToFinish(kReapMs);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    child->process.waitForProcessToFinish(kReapMs);
    if (child->process.getExitCode() != 0)
        return false;

    const auto xml = extractChildXml(child->output, token);
    if (xml.isEmpty())
        return false;

    xmlOut = xml;
    return true;
}

//==============================================================================
// Child mode
//==============================================================================

// Plugins write files relative to the working directory, which a child inherits from wherever the
// app was launched (often a source checkout), so they get a temp folder instead.
juce::File pluginScratchDirectory() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AgentSynthPluginScan");
}

bool enterPluginScratchDirectory() {
    const auto dir = pluginScratchDirectory();
    return dir.createDirectory().wasOk() && dir.setAsCurrentWorkingDirectory();
}

bool isParentGone(int originalParentPid, int currentParentPid) { return originalParentPid != currentParentPid; }

void startParentWatchdog(int pollMs) {
#if JUCE_MAC || JUCE_LINUX
    const int originalParent = static_cast<int>(getppid());
    std::thread([originalParent, pollMs] {
        while (!isParentGone(originalParent, static_cast<int>(getppid())))
            std::this_thread::sleep_for(std::chrono::milliseconds(pollMs));
        std::_Exit(1);
    }).detach();
#else
    juce::ignoreUnused(pollMs); // no portable parent-liveness probe wired up for Windows yet
#endif
}

std::optional<int> runPluginScanChildMode(const juce::StringArray& args, juce::String& xmlOut,
                                          bool suppressCrashDialog) {
    const int flagIndex = args.indexOf(PluginScanService::kScanArgvFlag);
    if (flagIndex < 0)
        return std::nullopt; // an ordinary app launch — the caller starts the application

    // From here on this process IS the scanner, so every exit path returns a code.
    if (flagIndex + 3 >= args.size())
        return 1; // needs a format, a file/identifier and the parent's token

    const auto formatName = args[flagIndex + 1];
    const auto fileOrIdentifier = args[flagIndex + 2];
    const auto token = args[flagIndex + 3];
    if (formatName.isEmpty() || fileOrIdentifier.isEmpty())
        return 1;
    if (!PluginScanService::isValidScanToken(token))
        return 1; // no token, no way to stamp output the parent will accept

    // Every early-return above has already happened, so this really is the isolated scan
    // child — safe to go quiet on a crash from here on, if the caller asked us to.
    if (suppressCrashDialog) {
        installQuietCrashHandlers();
        enterPluginScratchDirectory();
        startParentWatchdog();
    }

    // GUI initialisation before touching a format: AudioUnit needs a run loop to enumerate
    // components, and several VST3s assume a message thread exists during instantiation. This is
    // NOT the app — no window, no engine, no settings file.
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    juce::AudioPluginFormatManager manager;
    addHostedPluginFormats(manager);

    juce::AudioPluginFormat* format = nullptr;
    for (auto* candidate : manager.getFormats())
        if (candidate != nullptr && candidate->getName() == formatName)
            format = candidate;

    if (format == nullptr)
        return 1; // a format this build cannot host — the parent asked for something impossible

    // THE line this whole process exists to isolate: a stranger's binary is loaded and interrogated.
    // If it crashes or hangs, it takes this process and nothing else.
    juce::OwnedArray<juce::PluginDescription> found;
    juce::KnownPluginList list;
    list.scanAndAddFile(fileOrIdentifier, /*dontRescanIfAlreadyInList=*/false, found, *format);
    list.scanFinished();

    if (list.getNumTypes() == 0)
        return 1; // not a plugin we can host; the parent blacklists it

    if (auto xml = list.createXml())
        xmlOut = PluginScanService::childXmlBeginMarker(token) + "\n" + xml->toString() + "\n" +
                 PluginScanService::childXmlEndMarker(token);

    return xmlOut.isEmpty() ? 1 : 0;
}

} // namespace synth
