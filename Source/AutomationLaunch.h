#pragma once

#include <juce_core/juce_core.h>
#include <optional>

namespace synth {

// The command-line flag that puts the standalone app into automation-launch mode: the engine plays through the
// silent test device (SilentAudioDevice.h) instead of a real output, opens no MIDI input and never requests microphone
// permission (saved MIDI Remote devices still open without --automation).
inline constexpr const char* kNoAudioDeviceFlag = "--no-audio-device";
// The environment-variable equivalent of kNoAudioDeviceFlag; accepts "1"/"true"/"yes" (trimmed,
// case-insensitive).
inline constexpr const char* kNoAudioDeviceEnvVar = "AGENTSYNTH_NO_AUDIO_DEVICE";

// The command-line flag that starts the local test-mode server: `--automation <port>` (0 = any free port). It
// implies kNoAudioDeviceFlag and kNoKeychainFlag. The companions below only matter together with it.
inline constexpr const char* kAutomationFlag = "--automation";
// `--automation-motion` leaves the app's animations on (they are switched off under --automation otherwise).
inline constexpr const char* kAutomationMotionFlag = "--automation-motion";
// `--automation-visible` keeps the windows of an automation launch on screen and focusable, for a person who wants to
// watch. Without it an automation launch is hidden (docs/development/test-mode.md#hidden-windows).
inline constexpr const char* kAutomationVisibleFlag = "--automation-visible";
// `--automation-info <file>` also writes {"port":N,"pid":P} to that file once the server listens.
inline constexpr const char* kAutomationInfoFlag = "--automation-info";
// `--automation-parent <pid>`: the process that launched this one; the app quits once it is gone. Only a script passes
// it, so a launch by hand or through `open` never watches anything.
inline constexpr const char* kAutomationParentFlag = "--automation-parent";
// `--settings-dir <absolute dir>` keeps every setting and user-data folder of this process under that directory.
inline constexpr const char* kSettingsDirFlag = "--settings-dir";

// True when the test-mode server was asked for (kAutomationFlag present, whatever follows it). Such a launch also
// stays off the network and off shared machine state: no update check, no telemetry, no eager plugin scan and no
// MIDI device opened, so any number of instances run side by side.
bool isAutomationLaunch(const juce::StringArray& commandLineArgs);

// True when this launch must put no window on the user's screen and never take focus: a valid kAutomationFlag launch
// without kAutomationVisibleFlag.
bool isHiddenAutomationLaunch(const juce::StringArray& commandLineArgs);

// The port after kAutomationFlag (0..65535), or nullopt when the flag is absent or not followed by such a number.
std::optional<int> automationPortFromArgs(const juce::StringArray& commandLineArgs);

// The pid after kAutomationParentFlag (above 1), or nullopt without kAutomationFlag or when the value is not such a
// pid.
std::optional<int> automationParentPidFromArgs(const juce::StringArray& commandLineArgs);

// The value after `flag`, or an empty string when the flag is absent or last.
juce::String flagValueFromArgs(const juce::StringArray& commandLineArgs, const juce::String& flag);

// Called once at startup, before anything reads a setting: points settings and user data at the
// kSettingsDirFlag directory, or under kAutomationFlag at a fresh temporary one so a running real instance's
// settings file is never shared. Returns the directory now in use, or an empty string when nothing was redirected
// (or the given path was not absolute).
juce::String applySettingsDirForLaunch(const juce::StringArray& commandLineArgs);

// The command-line flag that silences the metronome click for this process (the toggle, the count-in and every other
// way of turning it on). Dev launches for an agent's in-app check pass it so a verification run is never heard across
// the room; the audio device stays open for the checks that need it.
inline constexpr const char* kMuteMetronomeFlag = "--mute-metronome";
// The environment-variable equivalent of kMuteMetronomeFlag; same "1"/"true"/"yes" semantics.
inline constexpr const char* kMuteMetronomeEnvVar = "AGENTSYNTH_MUTE_METRONOME";

// True if `commandLineArgs` has kMuteMetronomeFlag, or `envValue` (kMuteMetronomeEnvVar) is truthy.
bool isMuteMetronomeRequested(const juce::StringArray& commandLineArgs, const juce::String& envValue);

// `--play-after <seconds>` starts the transport that many seconds after launch, the way Play does, so a measuring
// script (Tools/ui-verify/idle_cpu.py) can read a playing app on the real audio device without driving the keyboard.
inline constexpr const char* kPlayAfterFlag = "--play-after";

// The seconds after kPlayAfterFlag (0..3600, fractions allowed), or nullopt when the flag is absent or its value is not
// such a number.
std::optional<double> playAfterSecondsFromArgs(const juce::StringArray& commandLineArgs);

// `--stop-after <seconds>` stops the transport that many seconds after launch, the way Stop does, so the same script
// can read the app idle again after a play (the "idle after play" row).
inline constexpr const char* kStopAfterFlag = "--stop-after";

// The seconds after kStopAfterFlag, with the same rules as playAfterSecondsFromArgs.
std::optional<double> stopAfterSecondsFromArgs(const juce::StringArray& commandLineArgs);

// True if `commandLineArgs` requests automation-launch mode via kNoAudioDeviceFlag or kAutomationFlag, or if
// `envValue` (as read from kNoAudioDeviceEnvVar) does.
bool isNoAudioDeviceLaunch(const juce::StringArray& commandLineArgs, const juce::String& envValue);

// The command-line flag that keeps the sign-in token out of the platform credential store for
// this process (in memory only). Automation launches (kNoAudioDeviceFlag) imply it.
inline constexpr const char* kNoKeychainFlag = "--no-keychain";
// The environment-variable equivalent of kNoKeychainFlag; same "1"/"true"/"yes" semantics.
inline constexpr const char* kNoKeychainEnvVar = "AGENTSYNTH_NO_KEYCHAIN";

// True if `commandLineArgs` has kNoKeychainFlag, or `envValue` (kNoKeychainEnvVar) is truthy.
bool isNoKeychainRequested(const juce::StringArray& commandLineArgs, const juce::String& envValue);

// True when this launch must not touch the keychain: kNoKeychainFlag/env, or an automation launch
// (isNoAudioDeviceLaunch).
bool isKeychainFreeLaunch(const juce::StringArray& commandLineArgs, const juce::String& noKeychainEnv,
                          const juce::String& noAudioDeviceEnv);

// The command-line flag (and env equivalent) that signs the fixed test account in for an automation launch
// (docs/development/test-mode.md#test-account).
inline constexpr const char* kTestAccountFlag = "--test-account";
inline constexpr const char* kTestAccountEnvVar = "AGENTSYNTH_TEST_ACCOUNT";

// True only for an automation launch (kAutomationFlag) that also has kTestAccountFlag or a truthy `envValue`
// (kTestAccountEnvVar). The flag or variable alone, in a normal launch, is never enough.
bool isTestAccountLaunch(const juce::StringArray& commandLineArgs, const juce::String& envValue);

// Called once at startup, before any AccountService or KeychainTokenStore exists: when
// isKeychainFreeLaunch() holds, switches KeychainTokenStore to its in-memory store for the
// process. Returns whether it did.
bool applyKeychainPolicyForLaunch(const juce::StringArray& commandLineArgs, const juce::String& noKeychainEnv,
                                  const juce::String& noAudioDeviceEnv);

} // namespace synth
