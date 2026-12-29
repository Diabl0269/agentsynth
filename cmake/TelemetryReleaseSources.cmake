# Only a release build may record and send usage statistics (docs/development/usage-statistics.md). A build made from
# source shares the installed app's settings folder, so it stays out of the counts. The release workflow
# (.github/workflows/build-artifacts.yml) passes ON; nothing else does. A release that loses the flag stops sending
# without any other sign. Guard: scripts/tests/telemetry-release-flag.test.sh.
option(AGENTSYNTH_RELEASE_BUILD "This is a release: the app may send opt-in usage statistics" OFF)
if(AGENTSYNTH_RELEASE_BUILD)
    target_compile_definitions(AgentSynth PRIVATE AGENTSYNTH_RELEASE_BUILD=1)
endif()
