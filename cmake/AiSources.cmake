# AI sources added to Core outside the main list in CMakeLists.txt, which sits at the repository's
# file-size cap. SoundShapeChecks reads only a parsed response (no graph, no provider), so it is
# also what Tools/AIEvalHarness and the tests score a model's answer with.
target_sources(Core PRIVATE
    Source/AI/ModuleRequest.h
    Source/AI/ModuleRequest.cpp
    Source/AI/AIIntegrationService/AIIntegrationServiceProjectEditKeepStages.cpp
    Source/AI/AIIntegrationService/AIIntegrationServiceProjectEditInsertCuts.cpp
    Source/AI/AIStateMapper/AIStateMapperMidiWiring.cpp
    Source/AI/AIStateMapper/AIStateMapperModuleTable.cpp
    Source/AI/AIStateMapper/AIStateMapperSavedJackEdges.cpp
    Source/AI/SoundShapeChecks.h
    Source/AI/SoundShapeChecks.cpp
    Source/AI/ProjectGenerate/SongLayout.h
    Source/AI/ProjectGenerate/SongLayout.cpp
    Source/AI/ProjectGenerate/SongBarRepair.h
    Source/AI/ProjectGenerate/SongBarRepair.cpp
    Source/AI/ProjectGenerate/SongBassRepair.h
    Source/AI/ProjectGenerate/SongBassRepair.cpp
    Source/AI/ProjectGenerate/LocalProjectPrompt.h
    Source/AI/ProjectGenerate/LocalProjectPrompt.cpp
    Source/AI/ProjectGenerate/ParamNameRepair.h
    Source/AI/ProjectGenerate/ParamNameRepair.cpp
    Source/AI/ChatTranscript.h
    Source/AI/ChatTranscript.cpp
    Source/AI/SongSteps/SongSteps.h
    Source/AI/SongSteps/SongSteps.cpp
    Source/AI/SongSteps/SongStepsMelody.cpp
    Source/AI/SongSteps/SongDetailsText.h
    Source/AI/SongSteps/SongDetailsText.cpp
    Source/AI/AIIntegrationService/AIIntegrationServiceSongSteps.cpp
    Source/AI/AIIntegrationService/AIIntegrationServiceProjectEditLaneTarget.cpp
    Source/AI/KnowledgeNote.h
    Source/AI/KnowledgeNote.cpp
    Source/AI/KnowledgeNotesFile.h
    Source/AI/KnowledgeNotesFile.cpp
    Source/AI/KnowledgeProjectDoc.h
    Source/AI/KnowledgeProjectDoc.cpp
    Source/AI/KnowledgeStore.h
    Source/AI/KnowledgeStore.cpp
    Source/AI/PlanRevert/PlanRevert.h
    Source/AI/PlanRevert/PlanRevert.cpp
    Source/AI/PlanRevert/PlanTrackRename.h
    Source/AI/PlanRevert/PlanTrackRename.cpp
    Source/AI/JsonDepth.h
    Source/AI/ReviewChatFile.h
    Source/AI/ReviewChatFile.cpp
)
