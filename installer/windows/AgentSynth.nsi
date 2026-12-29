; AgentSynth Windows installer (P5-6). Per-user install (no admin/UAC), built so WinSparkle's
; default "run the downloaded file" auto-update flow (see docs/development/auto-update.md) has a real
; installer to run instead of a bare portable exe.
;
; Invoked from CI as:
;   makensis /DVERSION=<marketing version, computed by the version job — see CMakeLists.txt's
;   SYNTH_MARKETING_VERSION> /DSTAGE_DIR=<dir containing "Agent Synth.exe" + agent-synth.exe + WinSparkle.dll + SoundPacks\>
;   installer\windows\AgentSynth.nsi
; Output filename is pinned to AgentSynthSetup.exe — the marketing site's download page
; (synth-platform/apps/web) references this exact name; don't rename without updating both.

!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!ifndef STAGE_DIR
  !define STAGE_DIR "..\..\build\AgentSynth_artefacts\Release"
!endif

!include "MUI2.nsh"

Name "Agent Synth"
; Relative to THIS SCRIPT'S OWN DIRECTORY (installer\windows\), not to makensis's invocation cwd —
; NSIS resolves a relative OutFile against the .nsi file's location regardless of where makensis is
; run from. A previous version of this comment claimed the opposite and pointed this at
; "installer\windows\AgentSynthSetup.exe", which resolved to the doubled, non-existent
; installer\windows\installer\windows\AgentSynthSetup.exe and failed with "Can't open output file"
; on every CI run (masked until 2026-08-25 by the makensis-not-on-PATH bug always failing first).
OutFile "AgentSynthSetup.exe"
Unicode True

; Per-user install, HKCU only — no admin elevation required. This keeps WinSparkle's silent-ish
; update flow (it already shows its own "update available" dialog before running this installer,
; so a UAC prompt wouldn't break anything, but per-user avoids it entirely) friction-free, and
; matches "no code-signing cert yet, no admin story" positioning (see docs/development/distribution.md).
InstallDir "$LOCALAPPDATA\AgentSynth"
RequestExecutionLevel user

!define MUI_ABORTWARNING
!define MUI_ICON "..\..\assets\brand\agentsynth.ico"
!define MUI_UNICON "..\..\assets\brand\agentsynth.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\Agent Synth.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Run Agent Synth"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "Install"
  SetShellVarContext current
  SetOutPath "$INSTDIR"

  ; Upgrade-in-place: WinSparkle has already asked the running app to quit (see
  ; WinSparkleUpdateManager.cpp's shutdown-request callback) by the time this installer runs, so
  ; overwriting files here doesn't hit a file lock.
  File "${STAGE_DIR}\Agent Synth.exe"
  File "${STAGE_DIR}\WinSparkle.dll"
  ; The command line tool (docs/ai/command-line.md). It is not put on PATH.
  File "${STAGE_DIR}\agent-synth.exe"
  ; The starter sound pack, read by SoundPackLibrary from beside the exe. Replaced whole on every upgrade.
  RMDir /r "$INSTDIR\SoundPacks"
  SetOutPath "$INSTDIR\SoundPacks"
  File /r "${STAGE_DIR}\SoundPacks\*.*"
  SetOutPath "$INSTDIR"

  WriteUninstaller "$INSTDIR\Uninstall.exe"

  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth" \
    "DisplayName" "Agent Synth"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth" \
    "UninstallString" "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth" \
    "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth" \
    "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth" \
    "Publisher" "Agent Synth"
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth" \
    "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth" \
    "NoRepair" 1

  CreateDirectory "$SMPROGRAMS\Agent Synth"
  CreateShortcut "$SMPROGRAMS\Agent Synth\Agent Synth.lnk" "$INSTDIR\Agent Synth.exe"
  CreateShortcut "$SMPROGRAMS\Agent Synth\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Uninstall"
  SetShellVarContext current

  Delete "$INSTDIR\Agent Synth.exe"
  Delete "$INSTDIR\WinSparkle.dll"
  Delete "$INSTDIR\agent-synth.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\SoundPacks"
  RMDir "$INSTDIR"

  Delete "$SMPROGRAMS\Agent Synth\Agent Synth.lnk"
  Delete "$SMPROGRAMS\Agent Synth\Uninstall.lnk"
  RMDir "$SMPROGRAMS\Agent Synth"

  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AgentSynth"
SectionEnd
