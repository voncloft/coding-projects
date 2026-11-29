# Todo List

`Todo List` is a small Qt6 Widgets app that opens a post-it-note style window for building checklists on demand.

## Features

- Use right-click menus for all controls; the note has no Add, Remove, or Format buttons or menu bar.
- Choose `Add Label` or `Add Checkbox` to insert a row at the clicked position, including between existing rows in a scrolled note.
- Labels are plain headings such as `8AM` and `10AM`, centered by default with no checkbox. Right-click a label and toggle `Center Text` for left alignment.
- Double-click a title, label, or task to edit its text.
- Hold and drag any label or checkbox row to move it. The line shows where it will land. Labels and tasks move independently.
- Right-click any row for editing, `Format Text`, `Move Up`, `Move Down`, or removal. Focus its text and use `Alt+Up` / `Alt+Down` for keyboard movement.
- `Format Text` provides font family, size, bold/italic and other font settings, text color, and a reset to the note's formatting.
- Right-click for `Color Scheme and Fonts...` to set the note background, foreground, checkbox colors, strike-through color, and base text size, or save the scheme as the default.
- Text, checkboxes, and layout scale with the window. Custom fonts also scale while retaining their formatting.
- Right-click and choose `Add Note` to open another independent note tab. Right-click a tab to add or close notes; double-click its title to rename it; drag tabs to reorder them.
- All open tabs reopen on a normal launch, including notes without separate files. The app remembers contents, titles, formatting, check marks, tab order, and the selected tab.
- The whole session saves automatically after changes and when the app closes. Closing a window with five notes restores those same five notes next time, without requiring five separate Save operations.
- Use right-click → `List` → `Save` or `Save As` to store a note as a separate JSON file. These files also autosave after edits. Open and Save dialogs remember the last folder chosen for a successful save.
- `Open` supports selecting multiple files and adds them in separate tabs, preserving the current note. Selecting an already open file activates its tab.
- Explicitly closing an individual note or replacing its document still offers Save/Discard/Cancel for changes without a saved file. Closing the whole app preserves those changes in the session instead.
- Atomic saves preserve the previous file if a write is interrupted or fails.
- Checkboxes strike through completed tasks. Use the right-click `List` menu to uncheck all tasks or remove all checked rows.
- Save and reopen `.json` files; older checklists remain compatible.
- Launch from KDE's desktop `Create New` submenu or Dolphin's `Create Todo List` action.

## Project Layout

- `src/` contains the Qt6 application.
- `assets/` contains the app SVG icon and Qt resource file.
- `scripts/run-todolist.sh` runs the built binary from the project root.
- `scripts/install-context-menu.sh` installs the local launcher, KDE service-menu entry, and a Plasma desktop override that adds the action to the desktop `Create New` submenu.
- `packaging/` contains the `.desktop` templates used by the install script.

## Build

```bash
cmake -S /home/von/projects/Todolist -B /home/von/projects/Todolist/build
cmake --build /home/von/projects/Todolist/build
```

After the build finishes, you can run the app directly:

```bash
/home/von/projects/Todolist/build/todolist
```

You can also use the wrapper:

```bash
/home/von/projects/Todolist/scripts/run-todolist.sh
```

## KDE Context Menu Install

Run:

```bash
/home/von/projects/Todolist/scripts/install-context-menu.sh
```

That script installs:

- `~/.local/bin/todolist-launcher`
- `~/.local/share/applications/com.von.TodoList.desktop`
- `~/.local/share/kio/servicemenus/create-todo-list.desktop`
- `~/.local/share/icons/hicolor/scalable/apps/com.von.TodoList.svg`
- `~/.local/share/plasma/plasmoids/org.kde.desktopcontainment`

It also:

- marks the `.desktop` files executable
- copies Plasma's `org.kde.desktopcontainment` package into your local user data directory
- patches `FolderViewLayer.qml` to add a `Create Todo List` action to `Plasmoid.contextualActions`
- refreshes KDE's service cache with `kbuildsycoca6` when available

## How the Context Menu Works

There are two integrations:

- A KIO service menu for Dolphin and other file-manager surfaces.
- A local Plasma desktop-containment override for the actual desktop `Create New` submenu.

The desktop entry exists because Plasma's `org.kde.contextmenu` containment plugin builds the desktop menu from `org.kde.desktopcontainment/contents/ui/FolderViewLayer.qml`. The installer creates a local copy of that package and injects `Create Todo List` into the `newMenu` action, which is the `Create New` submenu you see on the desktop.

On the desktop, the action should appear under `Create New`. The desktop entry launches the app from its desktop entry. The app defaults to the desktop folder when no path argument is provided. The Dolphin/file-manager action still passes the clicked directory through `%u`.

## Future Installs

To repeat this setup on another machine:

1. Clone or copy the project into a local path.
2. Build it with CMake.
3. Run `scripts/install-context-menu.sh`.
4. Restart `plasmashell`, or log out and back in, so Plasma reloads the local desktop-containment package.

## Notes

- The local `org.kde.desktopcontainment` override is user-scoped. It does not modify `/usr/share`.
- If Plasma is updated and KDE changes `FolderViewLayer.qml`, rerun `scripts/install-context-menu.sh` so your local override is refreshed from the current system package before the TodoList action is patched back in.

## File Format

Saved lists are JSON files with the extension `.json`. The app still opens older `.todo.json` files. Each file stores:

- the list title
- each item text
- whether the item is checked
- the row type (`checkbox` or `label`); older files without a type still load as checkboxes
- each label's text alignment (`left` or `center`)
- the active color theme

## Default Theme

The format dialog has two app-level theme actions:

- `Set As Default` saves the current color scheme in the app settings.
- `Clear Saved Default` removes that saved scheme and falls back to the built-in colors on future launches.

When the app starts, it loads the saved default theme automatically. If you open a saved `.json` file that contains its own theme, that file theme takes precedence for that document.

## Changelog

### 2026-11-29

- Added full session restoration for named and unnamed notes, multiple-file opening into tabs, and persistence of the last save folder.
- Fixed label/task/title editors inheriting note colors and transparent styling; input dialogs now use the desktop theme's readable colors and font.
- Replaced on-note controls with context menus, added insertion at the clicked row, and made all rows directly draggable.
- Added per-row font/color settings, responsive centered labels, and independent note tabs with session restoration.
- Added movable time/section labels and drag-and-drop ordering for all rows.
- Added optional centered text for individual labels.
- Added automatic saving for named files, visible save status, atomic writes, and protection against losing unsaved notes on close.
- Added regression checks for ordering, labels, autosave, reopening, and save failures. Build with `-DBUILD_TESTING=ON`, then run `ctest --test-dir <build-directory> --output-on-failure`.
