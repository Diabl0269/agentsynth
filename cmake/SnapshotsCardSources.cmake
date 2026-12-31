# A module card's snapshots: the header button, the floating panel with its map and knobs, and where a cable on the ring
# ends. Split out of AppUISources.cmake to keep that list under the file-size cap.
list(APPEND APPUI_SOURCES
    Source/UI/Graph/Snapshots/SnapshotListAdapter.h
    Source/UI/Graph/Snapshots/SnapshotListAdapter.cpp
    Source/UI/Graph/ModuleComponent/MorphStripModulation.h
    Source/UI/Graph/ModuleComponent/MorphStripModulation.cpp
    Source/UI/Graph/Snapshots/SnapshotKnobDisplay.h
    Source/UI/Graph/Snapshots/SnapshotKnobDisplay.cpp
    Source/UI/Graph/Snapshots/SnapshotPanels.h
    Source/UI/Graph/Snapshots/SnapshotPanels.cpp
    Source/UI/Graph/Snapshots/SnapshotsCard.h
    Source/UI/Graph/Snapshots/SnapshotsCard.cpp
    Source/UI/Graph/Snapshots/SnapshotsCardCables.cpp
    Source/UI/Graph/Snapshots/SnapshotsCardTestHooks.h
    Source/UI/Graph/Snapshots/SnapshotsPanel.h
    Source/UI/Graph/Snapshots/SnapshotsPanel.cpp
    Source/UI/Graph/Snapshots/SnapshotsPanelEdit.cpp
    Source/UI/Graph/Snapshots/SnapshotsPanelNotes.cpp
    Source/UI/Graph/Snapshots/SnapshotsPanelRings.cpp
)
