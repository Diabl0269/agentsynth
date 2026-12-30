# A module's stored snapshots and the per-block blend between them. Split out of the root list to keep CMakeLists.txt
# under the file-size cap.
target_sources(Core PRIVATE
    Source/Modules/ModuleBaseSnapshots.cpp
    Source/Modules/Snapshots/ModuleSnapshots.h
    Source/Modules/Snapshots/ModuleSnapshots.cpp
    Source/Modules/Snapshots/SnapshotBlend.h
    Source/Modules/Snapshots/SnapshotBlend.cpp
    Source/Modules/Snapshots/SnapshotRemoval.h
    Source/Modules/Snapshots/SnapshotVoices.h
    Source/Modules/Snapshots/SnapshotVoices.cpp
    Source/Modules/Snapshots/VoiceParams.h
    Source/Modules/Snapshots/VoiceParams.cpp
    Source/Modules/Snapshots/SnapshotRemoval.cpp
)
