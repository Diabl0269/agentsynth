# A module's stored snapshots and the per-block blend between them. Split out of the root list to keep CMakeLists.txt
# under the file-size cap.
target_sources(Core PRIVATE
    Source/Modules/ModuleBaseSnapshots.cpp
    Source/Modules/Snapshots/ModuleSnapshots.h
    Source/Modules/Snapshots/ModuleSnapshots.cpp
    Source/Modules/Snapshots/ModuleSnapshotsShare.cpp
    Source/Modules/Snapshots/MacroSnapshots.h
    Source/Modules/Snapshots/MacroSnapshots.cpp
    Source/Modules/Snapshots/MacroSnapshotsModule.h
    Source/Modules/Snapshots/MacroSnapshotNodes.h
    Source/Modules/Snapshots/MacroSnapshotNodes.cpp
    Source/AudioEngine/MacroSnapshotLatch.h
    Source/AudioEngine/MacroSnapshotLatch.cpp
    Source/Modules/Snapshots/SnapshotBlend.h
    Source/Modules/Snapshots/SnapshotBlend.cpp
    Source/Modules/Snapshots/SnapshotHold.h
    Source/Modules/Snapshots/SnapshotIdValues.h
    Source/Modules/Snapshots/HostedSnapshots.h
    Source/Modules/Snapshots/HostedSnapshots.cpp
    Source/Modules/Snapshots/HostedSnapshotsEdits.cpp
    Source/Modules/Snapshots/HostedSnapshotsShare.cpp
    Source/Modules/Snapshots/HostedSnapshotBlend.h
    Source/Modules/Snapshots/HostedSnapshotBlend.cpp
    Source/Plugin/Hosting/HostedParameterId.h
    Source/Plugin/Hosting/HostedPluginModuleSnapshots.cpp
    Source/Plugin/Hosting/PluginStateCapture.h
    Source/Modules/Snapshots/SnapshotRemoval.h
    Source/Modules/Snapshots/SnapshotVoices.h
    Source/Modules/Snapshots/SnapshotVoices.cpp
    Source/Modules/Snapshots/SnapshotRemoval.cpp
)
