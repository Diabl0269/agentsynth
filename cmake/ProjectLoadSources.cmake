# Decoding a project's samples and wavetables off the message thread while it opens on screen
# (docs/architecture/project-bundle.md#opening-a-project-on-screen), added to Core outside the main list in
# CMakeLists.txt, which sits at the repository's file-size cap. Also the repair that gives a port module no macro lists
# back to its macro as a project loads (Source/MacroPortRepair.h).
target_sources(Core PRIVATE
    Source/Project/DeferredAssetLoads.h
    Source/Project/DeferredAssetLoads.cpp
    Source/MacroPortRepair.h
    Source/MacroPortRepair.cpp
)

# A macro's designed face (docs/macros/custom-module-design.md): its data, validator and snippet remap.
target_sources(Core PRIVATE
    Source/MacroFace.h
    Source/MacroFace.cpp
    Source/MacroFaceSnippet.h
    Source/MacroFaceSnippet.cpp
)

# Custom module snippets and a snippet file's Export and Import (docs/layout/snippets-clipboard.md).
target_sources(Core PRIVATE
    Source/SnippetManager/SnippetManagerCustomModule.cpp
    Source/SnippetManager/SnippetManagerInternal.h
    Source/SnippetManager/SnippetManagerShare.cpp
)

