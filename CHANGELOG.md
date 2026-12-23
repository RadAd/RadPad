# Changelog

The changes in each version of RadPad that people using it would notice. The build publishes a version's section as the notes of its GitHub release, so its heading must be the version in `RadPad/Version.h`, such as `## 1.2.3` or `## 1.2.3-beta`. Changes since the last release go under Unreleased, which is renamed when the next one is made.

## Unreleased

### Improved
- Double-clicking a name with underscores selects all of it, and Ctrl+Delete and Ctrl+Backspace delete all of it

### Fixed
- A tab's right-click menu could open empty on every tab until RadPad was restarted

### Installer
- Asks before replacing a newer version of RadPad with an older one
- Installing an older version no longer leaves the newer version's language definitions and themes behind

## 1.2.0

### New
- **View > Show invisible characters** marks control characters, non-breaking spaces and zero-width characters, and the status bar names the one at the cursor
- ANSI colour codes are shown as colours in log files (new **Log** language) and in the output panel
- VBScript syntax highlighting
- **Whole word** option in Find/Replace (Alt+O)
- External tools can run in a Windows Terminal tab (`"output": "terminal"`)
- Menus have access keys, so they can be used from the keyboard
- If you don't have permission to open a file, RadPad offers to open it in a window running as administrator
- Windows running as administrator are marked in the title bar
- Opening a file that doesn't exist from the command line gives an empty tab with its name, and saving creates it
- Files with mixed line endings are detected and shown in the status bar

### Improved
- Ctrl+Left and Ctrl+Right treat a name with underscores as one word
- Shift+End no longer selects the line break
- The Open dialog starts on All Files
- Tidier Find panel, with icons for its options and a search box that fills the space
- The About box shows the icon and architecture, with links to the project and releases

### Fixed
- No gap was shown between a word as long as the tab width and a tab after it

### Installer
- RadPad is no longer added to **Open with** for `.bat`, `.cmd`, `.reg` and `.js` files, which made Windows ask which program to use when they were double-clicked
- `radpad` can be started from the Run box and Explorer's address bar
