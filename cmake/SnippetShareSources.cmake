# A snippet file's Export... and Import... prompts and their wiring. Split out of AppUISources.cmake, which is at the
# file-size cap.
target_sources(AppUI PRIVATE
    Source/MainComponent/MainComponentSnippetShare.cpp
    Source/MainComponent/MainComponentSnippetShareSeams.h
)
