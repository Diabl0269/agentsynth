# Save as Snippet's window, a snippet file's Export... and Import... prompts and their wiring, and the card notice for
# the sounds a snippet left out. Split out of AppUISources.cmake, which is at the
# file-size cap.
target_sources(AppUI PRIVATE
    Source/MainComponent/MainComponentSnippetShare.cpp
    Source/MainComponent/MainComponentSnippetShareSeams.h
    Source/MainComponent/MainComponentSnippetSave.cpp
    Source/UI/Chrome/SaveSnippetDialog.h
    Source/UI/Chrome/SaveSnippetDialog.cpp
    Source/UI/Graph/ModuleComponent/SamplerChrome/MissingSoundNotice.h
    Source/UI/Graph/ModuleComponent/SamplerChrome/MissingSoundNotice.cpp
)
