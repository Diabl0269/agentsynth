// ModuleLibraryInput.cpp -- mouse events (hover/press/drag/click), keyboard navigation
// (Up/Down/Left/Right/Enter, including the searchEditor KeyListener interception) and starting a
// drag-and-drop session for a row.
#include "ModuleLibraryComponent.h"
#include "ModuleLibrarySnippetRow.h"
#include "SnippetManager/ReadyMadeCards.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/SearchPillField.h"

void ModuleLibraryComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (verticalScrollBar.isVisible())
        verticalScrollBar.mouseWheelMove(e.getEventRelativeTo(&verticalScrollBar), wheel);
    else
        juce::Component::mouseWheelMove(e, wheel);
}

void ModuleLibraryComponent::mouseMove(const juce::MouseEvent& e) {
    const bool wasTopStripHovered = topStripHovered;
    const bool wasHelpButtonHovered = helpButtonHovered;
    topStripHovered = isInTopStrip(e.y);
    // The help button shares the strip's row, so its own hover is a sub-check within it —
    // shares getHelpButtonBounds() with paint() and mouseDown() (see that method's comment).
    helpButtonHovered = topStripHovered && getHelpButtonBounds().contains(e.getPosition());
    const bool wasImportHovered = importHovered;
    importHovered = isOnImportControl(e.getPosition());

    const int entryUnderMouse = getEntryIndexAtComponentY(e.y);
    // Only interactive rows can be hovered; headers and hints clamp to -1.
    const int newIndex = isInteractiveEntry(entryUnderMouse) ? entryUnderMouse : -1;

    if (newIndex != hoveredIndex || topStripHovered != wasTopStripHovered ||
        helpButtonHovered != wasHelpButtonHovered || importHovered != wasImportHovered) {
        hoveredIndex = newIndex;

        // Update tooltip: the shared TooltipWindow (owned by MainComponent) reads
        // this component's tooltip string on each hover. Setting it here on hover
        // change means each draggable row surfaces its per-module description.
        if (importHovered) {
            setTooltip("Add a snippet file (.agsnip) to your library.");
        } else if (helpButtonHovered) {
            setTooltip("Open a quick guide to using the module library.");
        } else if (topStripHovered) {
            setTooltip("Collapse or expand every category in the library.");
        } else if (hoveredIndex >= 0) {
            setTooltip(tooltipForEntry(hoveredIndex));
        } else {
            setTooltip(kDefaultTooltip);
        }

        repaint();
    }

    // Update cursor: grab hand for draggable items, pointing hand for the clickable chrome.
    // An unavailable row is not draggable, so it must not advertise the grab hand.
    if (hoveredIndex >= 0 && isDraggableEntry(hoveredIndex) && isEntryEnabled(hoveredIndex))
        setMouseCursor(synth::ui::dragGrabCursor());
    else if (importHovered || topStripHovered || isHeaderEntry(entryUnderMouse) || isSubHeaderEntry(entryUnderMouse) ||
             isActionEntry(hoveredIndex))
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void ModuleLibraryComponent::mouseExit(const juce::MouseEvent&) {
    if (hoveredIndex != -1 || topStripHovered || helpButtonHovered || importHovered) {
        hoveredIndex = -1;
        importHovered = false;
        topStripHovered = false;
        helpButtonHovered = false;
        setTooltip(kDefaultTooltip);
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void ModuleLibraryComponent::mouseDown(const juce::MouseEvent& e) {
    pressedIndex = -1;

    if (isInTopStrip(e.y)) {
        if (getHelpButtonBounds().contains(e.getPosition())) {
            showHelpPopover();
            return;
        }
        toggleAllSections();
        return;
    }

    const int index = getEntryIndexAtComponentY(e.y);
    if (index < 0 || index >= (int)entries.size())
        return;

    // The arrows and Return go on from the pressed row. The press does not take keyboard focus: the panel only hands
    // its keys over from the search field, and a drag to the canvas must not leave them here.
    if (isKeyboardNavigableEntry(index) && index != keyboardFocusedIndex) {
        keyboardFocusedIndex = index;
        refreshAccessibilityValue();
        repaint();
    }

    const auto& entry = entries[(size_t)index];

    if (entry.kind == RowKind::Header) {
        if (entry.text == kSnippetsHeader && pressSuppressesRowDrag(e.mods)) {
            showSnippetsHeaderMenu();
            return;
        }
        if (isOnImportControl(e.getPosition())) {
            if (onSnippetImportRequested)
                onSnippetImportRequested();
            return;
        }
        toggleSection(entry.text);
        return;
    }

    if (entry.kind == RowKind::EmptyHint)
        return;

    if (entry.kind == RowKind::SubHeader) {
        toggleSection(subsectionKey(entry.section, entry.text));
        return;
    }

    // Click-activated rows (the scan command, and plugin rows, which support BOTH click-to-add
    // and drag-to-place) defer to mouseUp/mouseDrag. Module and snippet rows keep starting their
    // drag on mouse-down, which is what every existing drag test drives.
    // TRUE right button, deliberately not isPopupMenu(): on macOS JUCE defines
    // popupMenuClickModifier as (rightButtonModifier | ctrlModifier), so isPopupMenu() is also
    // true for Ctrl+LEFT-click — and Ctrl is the insert-between drag modifier. Testing
    // isPopupMenu() here meant a Ctrl-held press on a library row never started a drag at all,
    // so Ctrl+drag-from-library could not reach the canvas. Right-click still suppresses drags.
    if (entry.kind == RowKind::Action || entry.kind == RowKind::Plugin) {
        if (!pressSuppressesRowDrag(e.mods))
            pressedIndex = index;
        return;
    }

    if (entry.kind == RowKind::Snippet && pressSuppressesRowDrag(e.mods)) {
        showSnippetContextMenu(index);
        return;
    }

    if (pressSuppressesRowDrag(e.mods))
        return;

    // An unavailable row must not start a drag at all — accepting one and then dropping it on
    // the floor reads as the canvas being broken rather than the module being unavailable.
    if (!isEntryEnabled(index))
        return;

    startDragForEntry(index);
}

void ModuleLibraryComponent::showSnippetContextMenu(int index, std::optional<juce::Rectangle<int>> screenAnchor) {
    const auto name = entries[(size_t)index].text;
    juce::PopupMenu m;
    m.addItem("Export...", [this, name] {
        if (onSnippetExportRequested)
            onSnippetExportRequested(name);
    });
    m.addItem("Delete Snippet", [this, name] {
        if (onSnippetDeleteRequested)
            onSnippetDeleteRequested(name);
    });
    if (showContextMenuHook_) {
        showContextMenuHook_(m);
        return;
    }
    const auto options = synth::ui::contextMenuOptions(screenAnchor);
    m.showMenuAsync(options);
}

void ModuleLibraryComponent::showSnippetsHeaderMenu(std::optional<juce::Rectangle<int>> screenAnchor) {
    juce::PopupMenu m;
    m.addItem("Import...", [this] {
        if (onSnippetImportRequested)
            onSnippetImportRequested();
    });
    if (showContextMenuHook_) {
        showContextMenuHook_(m);
        return;
    }
    m.showMenuAsync(synth::ui::contextMenuOptions(screenAnchor));
}

bool ModuleLibraryComponent::isOnImportControl(juce::Point<int> p) const {
    for (const auto& row : buildRows())
        if (entries[(size_t)row.entryIndex].kind == RowKind::Header &&
            entries[(size_t)row.entryIndex].text == kSnippetsHeader)
            return !isInPinnedChrome(p.y) &&
                   synth::ui::snippetImportRect(getRowContentWidth(), row.y).contains(p.x, p.y + scrollOffset);
    return false;
}

bool ModuleLibraryComponent::showContextMenuForKeyboardFocus() {
    if (keyboardFocusedIndex < 0 || keyboardFocusedIndex >= (int)entries.size())
        return false;
    const auto& focused = entries[(size_t)keyboardFocusedIndex];
    const bool snippetsHeader = focused.kind == RowKind::Header && focused.text == kSnippetsHeader;
    if (focused.kind != RowKind::Snippet && !snippetsHeader)
        return false;
    for (const auto& row : buildRows()) {
        if (row.entryIndex != keyboardFocusedIndex)
            continue;
        const juce::Rectangle<int> rowBounds(0, row.y - scrollOffset, getWidth(), row.height);
        if (snippetsHeader)
            showSnippetsHeaderMenu(localAreaToGlobal(rowBounds));
        else
            showSnippetContextMenu(keyboardFocusedIndex, localAreaToGlobal(rowBounds));
        return true;
    }
    return false;
}

void ModuleLibraryComponent::mouseDrag(const juce::MouseEvent& e) {
    // Only the click-activated kinds get here with a pending press; everything else already
    // started its drag on mouse-down.
    if (pressedIndex < 0)
        return;
    if (entries[(size_t)pressedIndex].kind != RowKind::Plugin)
        return; // the scan command is a button, not a drag source
    if (e.getDistanceFromDragStart() < kDragStartThresholdPx)
        return;

    const int index = pressedIndex;
    pressedIndex = -1;
    startDragForEntry(index);
}

void ModuleLibraryComponent::mouseUp(const juce::MouseEvent& e) {
    const int index = pressedIndex;
    pressedIndex = -1;
    if (index < 0 || e.mouseWasDraggedSinceMouseDown())
        return;
    activateRow(index);
}

bool ModuleLibraryComponent::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::upKey))
        return moveKeyboardFocus(-1);
    if (key.isKeyCode(juce::KeyPress::downKey))
        return moveKeyboardFocus(1);
    if (key.isKeyCode(juce::KeyPress::leftKey))
        return handleFoldKey(true);
    if (key.isKeyCode(juce::KeyPress::rightKey))
        return handleFoldKey(false);
    if (key == juce::KeyPress::returnKey)
        return handleEnterKey();
    return false;
}

bool ModuleLibraryComponent::keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) {
    if (originatingComponent != searchEditor.get())
        return false;
    if (key.isKeyCode(juce::KeyPress::upKey))
        return moveKeyboardFocus(-1);
    if (key.isKeyCode(juce::KeyPress::downKey))
        return moveKeyboardFocus(1);
    if (key != juce::KeyPress::returnKey)
        return false;
    if (keyboardFocusedIndex >= 0)
        return handleEnterKey();
    // Typing a query and pressing Return inserts the first match (type "filt", Return -> Filter), the same as
    // arrowing down to that row and pressing Return. With no query there is nothing to pick, so Return keeps its
    // normal (consumed, no-op) TextEditor behaviour.
    if (searchEditor->getText().isEmpty())
        return false;
    for (const int index : navigableEntryIndices()) {
        if (!isDraggableEntry(index) || !isEntryEnabled(index))
            continue;
        keyboardFocusedIndex = index;
        refreshAccessibilityValue();
        repaint();
        return handleEnterKey();
    }
    return false;
}

bool ModuleLibraryComponent::isKeyboardNavigableEntry(int index) const {
    return index >= 0 && index < (int)entries.size() && entries[(size_t)index].kind != RowKind::EmptyHint;
}

std::vector<int> ModuleLibraryComponent::navigableEntryIndices() const {
    std::vector<int> result;
    for (const auto& row : buildRows())
        if (isKeyboardNavigableEntry(row.entryIndex))
            result.push_back(row.entryIndex);
    return result;
}

bool ModuleLibraryComponent::moveKeyboardFocus(int delta) {
    const auto navigable = navigableEntryIndices();
    if (navigable.empty())
        return delta < 0 && onUpFromTop && onUpFromTop();

    int pos = -1;
    for (size_t i = 0; i < navigable.size(); ++i) {
        if (navigable[i] == keyboardFocusedIndex) {
            pos = (int)i;
            break;
        }
    }
    // Down from the search field put the cursor on the first row, so Up from that row returns to the field (cursor
    // cleared, focus stays); Up from the field itself (no cursor) goes to the Modules / Sounds switch.
    if (delta < 0 && pos == 0) {
        keyboardFocusedIndex = -1;
        refreshAccessibilityValue();
        repaint();
        return true;
    }
    if (delta < 0 && pos < 0 && onUpFromTop && onUpFromTop())
        return true;

    const int next = (pos < 0) ? (delta > 0 ? 0 : (int)navigable.size() - 1)
                               : juce::jlimit(0, (int)navigable.size() - 1, pos + delta);
    keyboardFocusedIndex = navigable[(size_t)next];
    refreshAccessibilityValue();
    scrollKeyboardFocusIntoView();
    repaint();
    return true;
}

bool ModuleLibraryComponent::handleFoldKey(bool collapse) {
    if (keyboardFocusedIndex < 0 || keyboardFocusedIndex >= (int)entries.size())
        return false;
    const auto& entry = entries[(size_t)keyboardFocusedIndex];
    if (entry.kind == RowKind::Header) {
        setSectionCollapsed(entry.text, collapse);
        refreshAccessibilityValue();
        return true;
    }
    if (entry.kind == RowKind::SubHeader) {
        setSectionCollapsed(subsectionKey(entry.section, entry.text), collapse);
        refreshAccessibilityValue();
        return true;
    }
    return false;
}

bool ModuleLibraryComponent::handleEnterKey() {
    if (keyboardFocusedIndex < 0)
        return false;
    activateRow(keyboardFocusedIndex);
    return true;
}

void ModuleLibraryComponent::scrollKeyboardFocusIntoView() {
    if (keyboardFocusedIndex < 0)
        return;
    for (const auto& row : buildRows()) {
        if (row.entryIndex != keyboardFocusedIndex)
            continue;
        const int viewportTop = kPinnedChromeHeight;
        const int viewportBottom = getHeight();
        const int rowTop = row.y - scrollOffset;
        const int rowBottom = rowTop + row.height;
        if (rowTop < viewportTop)
            setScrollOffset(scrollOffset - (viewportTop - rowTop));
        else if (rowBottom > viewportBottom)
            setScrollOffset(scrollOffset + (rowBottom - viewportBottom));
        return;
    }
}

void ModuleLibraryComponent::setKeyboardFocusedIndexForTest(int index) {
    keyboardFocusedIndex = isKeyboardNavigableEntry(index) ? index : -1;
    clampKeyboardFocusToVisibleRow();
    refreshAccessibilityValue();
    repaint();
}

void ModuleLibraryComponent::startDragForEntry(int index) {
    const auto& entry = entries[(size_t)index];

    juce::String payload = entry.text;
    if (entry.kind == RowKind::Snippet)
        payload = synth::SnippetManager::payloadForName(entry.text);
    else if (entry.kind == RowKind::ReadyMade)
        payload = synth::SnippetManager::payloadForName(synth::ReadyMadeCards::keyForName(entry.text));
    else if (entry.kind == RowKind::Plugin)
        payload = identityForEntry(entry).toDragPayload();

    juce::Image dragImage(juce::Image::ARGB, 150, 30, true);
    juce::Graphics dg(dragImage);
    dg.setColour(juce::Colours::white);
    dg.setFont(juce::Font(juce::FontOptions(16.0f)));
    dg.drawText(entry.text, dragImage.getBounds(), juce::Justification::centred, false);

    // allowDraggingToOtherJuceWindows: the canvas that takes the drop may be in a window of its own.
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        container->startDragging(payload, this, dragImage, true);
}
