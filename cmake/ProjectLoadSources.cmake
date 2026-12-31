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
    Source/MacroFaceHeader.h
    Source/MacroFace.cpp
    Source/MacroFaceSnippet.h
    Source/MacroFaceSnippet.cpp
)

# Custom module snippets and a snippet file's Export and Import (docs/layout/snippets-clipboard.md).
target_sources(Core PRIVATE
    Source/SnippetManager/SnippetManagerCustomModule.cpp
    Source/SnippetManager/SnippetManagerInternal.h
    Source/SnippetManager/SnippetManagerShare.cpp
    Source/SnippetManager/SnippetSounds.h
    Source/SnippetManager/SnippetSoundsInternal.h
    Source/SnippetManager/SnippetSoundsCapture.cpp
    Source/SnippetManager/SnippetSoundsRestore.cpp
    Source/SnippetManager/SnippetMacroSnapshots.h
    Source/SnippetManager/SnippetMacroSnapshots.cpp
    Source/SnippetManager/SnippetSoundsBundle.cpp
)

# The card width steps (1, 1.5, 2, 2.5 card columns) a card layout stores, and the pure rules over them
# (docs/layout/card-width-steps.md); shared by a built-in card and a macro face.
target_sources(Core PRIVATE
    Source/Modules/CardWidthSteps.h
    Source/Modules/CardWidthSteps.cpp
)
