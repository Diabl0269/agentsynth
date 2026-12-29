# AI Panel shortcuts

The AI panel's title bar has three icon buttons; each has a rebindable key that works while focus is anywhere in the panel
(the message box, the title bar, the message list) and is named in the button's tooltip and in the Cmd-hold hint overlay.
A fourth key, Ask About Selection, has no button: it is named in the selection chips' tooltips. They are their own
**AI Panel** category, so they share keys freely with every other category. From outside the panel each key opens the
panel first (a global key, `globalOpeningOwner`).

| Shortcut (macOS) | Windows / Linux | Action |
|------------------|-----------------|--------|
| Opt+Cmd+N | Ctrl+Alt+N | New Chat (`aiNewChat`) |
| Opt+Cmd+Y | Ctrl+Alt+Y | Open History (`aiHistory`): the list opens under the History button; while it is open it holds the keys, so Esc or a click on the button closes it |
| Opt+Cmd+E | Ctrl+Alt+X | Export Chat (`aiExportChat`): off the Mac Ctrl+Alt+E is taken by the plug-in window toggle and the mixer EQ toggle |
| Opt+Cmd+A | Ctrl+Alt+A | Ask About Selection (`aiAskAboutSelection`): opens the panel, shows the [selection chips](../ai/chat-component.md#selection-as-context) (even ones sent or removed) and puts the caret in the request field; pressed again on what is already there it takes it off. It never removes a [pinned chip](../ai/chat-pins.md) added another way |

A fifth, Point at Something, has no button either:

| Shortcut (macOS) | Windows / Linux | Action |
|------------------|-----------------|--------|
| Opt+Cmd+P | Ctrl+Alt+P | Point at Something (`aiPoint`): opens the panel and starts [Point](../ai/chat-component.md#point); pressed again it leaves |

A sixth, Edit Last Message, also has no button, and it is not global:

| Shortcut | Windows / Linux | Action |
|----------|-----------------|--------|
| Up | Up | Edit Last Message (`aiEditLastMessage`): in the AI panel's request field when it is empty and a message was sent, opens that message to [edit](../ai/chat-component.md#edit-a-sent-message-with-versions); with text in the field Up steps focus as before. Panel scope, rebindable |

Inside Point mode, Tab, Shift+Tab, Left and Right step a candidate part, Return points at it and Esc leaves; the overlay
holds the keys, so none of them reaches the canvas or the app's shortcuts.

In the request field, typing `@` and a letter opens the [names list](../ai/chat-component.md#context-from-anywhere): Up and Down move the lit row, Return or Tab add it, Esc closes the list (and only the list). The + beside the field is a Tab stop before the field; Return or Space opens its menu, whose submenus open with Right and close with Left.

Left and Right move between the three buttons once one has focus (Tab reaches the first), Return or Space presses it (History takes Return and a click only: Space stays play/stop, since it opens a list).

