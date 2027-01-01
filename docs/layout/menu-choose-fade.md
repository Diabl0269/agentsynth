# Choosing a menu row

How a menu or drop-down leaves in one fade when a row is chosen. The general rule for closing windows is in [Popup windows](animation.md#popup-windows).

JUCE deletes the chosen menu (or ComboBox list) without hiding it and runs the choice before any posted work, so a picture opened after the deletion left a gap as long as the choice took: the menu vanished, came back, then faded. `PopupMotion::attachMenu` (menus only) attaches a modal callback of its own. The callback attached last runs first, so it hides the window while it is still whole and the menu leaves as on Escape.

A submenu is deleted with no callback at all on every close; its picture is retaken on each repaint, so the lit row stays lit, and on macOS it opens inside the deletion, with no gap. Windows and Linux open it one turn later (opening a native window there while another is being destroyed crashed on Windows).

Tests: `PopupMenuChoose` (`Tests/UI/Layout/PopupMenuChooseTests.cpp`), which reads the screen from inside the choice's callbacks, where the gap was.
