# <img src="docs/icon.png" width="48" height="48" alt=""> RadPad

[![Build](https://github.com/RadAd/RadPad/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/RadAd/RadPad/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/RadAd/RadPad)](https://github.com/RadAd/RadPad/releases/latest)
![GitHub Downloads](https://img.shields.io/github/downloads/RadAd/RadPad/total)
[![GitHub Commits Since Latest](https://img.shields.io/github/commits-since/RadAd/RadPad/latest)](https://github.com/RadAd/RadPad/commits/master)
![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D4?logo=windows&logoColor=white)
![Architectures](https://img.shields.io/badge/arch-x64%20%7C%20x86%20%7C%20ARM64-2F5C8F)
[![Visual Studio 2026](https://img.shields.io/badge/Visual%20Studio-2026-5C2D91)](#requirements)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)
![WinUI 3](https://img.shields.io/badge/WinUI%203-Windows%20App%20SDK%202.7-5B7CFA)

A tabbed Notepad clone built with WinUI 3 (Windows App SDK 2.7) and C++/WinRT.

![RadPad editing a C++ file, with tabs, syntax highlighting, rainbow brackets and the status bar](docs/screenshot.png)

## Features
- Tabs in the title bar: new (Ctrl+N / Ctrl+T / +), close (Ctrl+W, Ctrl+F4), switch to recently used tabs (Ctrl+Tab goes to the previous tab; hold Ctrl and press Tab again to go further back, Ctrl+Shift+Tab to go the other way), jump to a tab (Ctrl+1..9), reorder by dragging
- Right-click a tab to copy its file name or full path, open its folder in Explorer with the file selected, or close it, the other tabs, or the tabs to its right
- **Tools** menu: your own external programs, run on the current file (see below). Tools such as compilers and linters can show their output in a panel below the editor, where double-clicking an error opens the file at that line.
- Open (multi-select), Save, Save As (with an Encoding picker), Save All (Ctrl+Alt+S); prompts to save when closing a tab or the window
- **File > Open URL** (Ctrl+Shift+O) downloads a web page or file into a new tab. The address box starts with the clipboard's contents if they're an address. Links dragged from a browser onto the window, and addresses given on the command line, open the same way. The tab is read-only, as it isn't tied to a file: Save As saves a copy, which can then be edited. Opening an address that's already open goes to its tab. Files over 256 MB aren't opened.
- Files inside zip files open too, read-only in the same way. Choose one by browsing into the zip file in the Open dialog, or give its path through the zip file, as Explorer shows it (`C:\Files\archive.zip\folder\notes.txt`), on the command line. RadPad reads it through Windows' own zip support. It can't save back into the zip file, so Save As saves a copy elsewhere.
- Downloaded files and files from zip files go into **File > Recent files**, and come back with the other tabs after a restart (see below), with their text as it was when opened
- Files changed by another program while open are reloaded automatically, and the reload can be undone. If the tab has unsaved changes, RadPad asks first. A file deleted while open stays in its tab, marked unsaved, so saving puts it back.
- The Open and Save As file type lists include every loaded language, using the extensions in its definition. Save As starts on the document's language, and a new document is suggested that language's first extension.
- Detects UTF-8, UTF-8 BOM, UTF-16 LE/BE and ANSI encodings, plus CRLF/LF/CR line endings; you can change either from the status bar. A file with mixed line endings gets its most common one, which saving uses for every line: the status bar shows "Mixed →" and says so
- Undo/Redo, Cut/Copy/Paste, Find/Replace (match case, whole word, regular expressions, wrap around, incremental search that finds as you type, highlighting of every match in view, toggled with Alt+C, Alt+O, Alt+R, Alt+W, Alt+I and Alt+H in the find panel, F3 / Shift+F3; Ctrl+F3 / Ctrl+Shift+F3 find the selected text, or the word at the caret), Go to line (Ctrl+G), change case (Ctrl+U lower case, Ctrl+Shift+U upper case, or title case from **Edit > Change case**; with nothing selected, the word at the caret), Time/Date (F5)
- **Regular expression** in the Find panel uses JavaScript-style patterns. `^` and `$` match at the start and end of each line and `\n` matches a line break. In the replacement, `$1` (or `$&` for the whole match) inserts what was matched and `\n` and `\t` insert a line break or tab.
- Enter starts the new line with the same indentation as the line before (its leading spaces and tabs). On a line that's only indentation, the indentation moves to the new line, so no trailing whitespace is left behind.
- Home goes to the first non-whitespace character of the line; pressing it again goes to the very start. Shift+Home selects the same way. On a wrapped row, Home first goes to the start of that row.
- Ctrl+Left and Ctrl+Right move by word, treating a name with underscores, such as `line_count`, as one word. With Shift they select the same way, Ctrl+Delete and Ctrl+Backspace delete up to where Ctrl+Right and Ctrl+Left would go, and double-clicking selects such a name whole.
- **Ctrl+]** goes to the matching bracket (also **Edit > Go to matching bracket**): from next to a bracket to its partner, or from inside brackets to the closing one. **Ctrl+Shift+]** selects from one bracket to the other. Brackets in strings and comments are skipped.
- Tabs and indentation, under **Format > Tabs** or the status bar button: the Tab key inserts either a tab or spaces up to the next multiple of the indent size (1–8). Ctrl+I always inserts a tab character, for files that need real tabs such as makefiles. Tab characters display at a chosen width (1–8 spaces, default 8). With more than one line selected, Tab indents the selected lines; Shift+Tab outdents them, or the current line if nothing is selected.
- Word wrap, font picker (all system fonts), zoom (Ctrl+Plus/Minus/0, Ctrl+mouse wheel), status bar toggle
- Word wrap, zoom, the tab and indentation settings, show whitespace, trailing whitespace highlighting and rainbow brackets belong to each tab: changing them affects only the current tab. New tabs start with the defaults set in **Format > Default settings**, which also has the encoding and line ending for new documents, and can copy the current tab's settings.
- **View > Show whitespace** marks spaces with `·` and tabs with `→`. Markers are drawn over the editor rather than inserted into the text. It's only available with a monospaced font and word wrap off, because markers are placed by line and column.
- **View > Highlight trailing whitespace** (on by default) shades spaces and tabs at the ends of lines, including lines that are only whitespace. Whitespace ending at the cursor isn't shaded, so it doesn't flash while you type.
- **View > Show invisible characters** (on by default, for every tab) marks characters that would otherwise show as nothing or look like an ordinary space. Control characters (ESC, BEL, DEL and the like) become a filled box with their Unicode control picture, such as `␛`; non-breaking spaces get an outline; zero-width and formatting characters (zero-width space, byte order mark, direction marks and overrides, soft hyphen) get a thin bar where they sit. It works with any font and with word wrap. When the cursor is just before one, the status bar names it, such as `U+200B ZWSP`.
- **View > Rainbow brackets** (on by default) colours `()`, `[]` and `{}` in code by how deeply they're nested, cycling through three colours.
- With word wrap on, a `↵` marker in the right margin shows each row that continues on the next row, so wrapped lines can be told apart from separate lines.
- Syntax highlighting for Batch, C, C++, C#, CSS, Go, HTML (including `<script>` and `<style>`), INI, Inno Setup (`.iss`), Java, JavaScript, JSON, Log, Lua, Markdown, PowerShell, Python, Resource Script (`.rc`), Rust, SQL, TypeScript, VBScript and XML. In Markdown, headings, bold and italic text, code, links, lists, quotes and tables are coloured, and a fenced code block that names its language (` ```cpp `, ` ```python ` …) is coloured as that language. Log (`.log`) shows the colours set by ANSI escape codes, as in output captured from a terminal: the text after a colour code takes that colour from the theme's 16 ANSI colours, and the codes themselves are dimmed (a darker comment colour). Only the text colour is shown; bold makes the eight normal colours bright, as most terminals do, 256-colour and RGB codes use the nearest of the 16, and background colours and other styles are ignored. For a log with another extension, pick Log from the language menu. The language is picked from the file extension and can be changed from **Format > Language** or the status bar. Colours come from the colour theme chosen under **View > Color theme**: Visual Studio (the default), GitHub, Solarized, Monokai or One Dark, or your own (see below). Files over 1,000,000 characters are shown as plain text. Languages are defined in JSON files that users can add to (see below).
- Open files from the command line or by dragging them onto the window. Files given on the command line (including from the taskbar jump list) open as tabs in the RadPad window already open on the current virtual desktop, if there is one, otherwise in a new window. A file that doesn't exist opens as an empty tab with its name, and saving creates it; its folder has to exist. If you don't have permission to open a file, RadPad offers to open it in a window running as administrator. Files opened from a program running as administrator only go to RadPad windows that are too. Starting RadPad without files always opens a new window, as does middle-clicking (or Shift+clicking) its taskbar button.
- **File > Recent files** lists the last 10 files opened or saved, newest first. Choosing a file that no longer exists removes it from the list.
- The same files appear under **Recent** when you right-click RadPad on the taskbar. A file removed there with **Remove from this list** is also removed from **File > Recent files**.
- Unsaved work survives crashes and restarts. Each window keeps a copy of its tabs on disk, unsaved changes and undo history included, updated a few seconds after each change; closing the window normally deletes it. When Windows shuts down, restarts or signs out, or an installer closes RadPad, the copy is brought up to date and the settings are saved. Windows starts RadPad again afterwards if **Settings > Accounts > Sign-in options > Automatically save my restartable apps** is on. Otherwise, and after RadPad crashes or is ended, or the power goes, the next RadPad you start brings the tabs back, with one window for each window that was open. At most the last few seconds of typing can be lost. Each window goes back to its position and size, maximized or minimized if it was, and to the virtual desktop it was on if that desktop still exists. Blank new tabs aren't kept. The copies are kept in a `Sessions` folder in RadPad's data folder (see `MainWindow.Session.cpp`).
- Settings and the recent files list are saved to `%LOCALAPPDATA%\RadPad\settings.ini` (UTF-16, so paths in any language are kept)

## Colour themes
**View > Color theme** picks the colours used for syntax highlighting. Each theme is a JSON file, loaded at startup from:

1. `Themes` next to `RadPad.exe`: the built-in themes.
2. `%LOCALAPPDATA%\RadPad\Themes`: your own. **View > Color theme > Open themes folder** opens it.

A theme with the same `name` as a built-in one replaces it. Use **Reload themes** to apply edits without restarting. Files that can't be loaded are listed in a message, with the reason.

A theme has a `light` set of colours, a `dark` set, or both. With both, the editor follows Windows' light or dark mode. With only one, that set is used in either mode, and if the app's mode doesn't match it, the editor switches to match so the cursor and selection stay visible.

```json
{
  "name": "Paper",
  "light": {
    "background": "#FFFFFF",
    "text": "#333333",
    "comment": "#999999",
    "keyword": "#0055AA",
    "string": "#AA5500"
  }
}
```

Colours are written `#RRGGBB`. The colour names are `text`, `comment`, `keyword`, `type`, `string`, `number`, `preprocessor`, `tag`, `attribute`, `variable`, `property`, `macro`, `bracket1` to `bracket3` (the rainbow bracket colours), `escape` (escape sequences in strings, such as `\n`), and the 16 ANSI colours for Log files: `ansiBlack`, `ansiRed`, `ansiGreen`, `ansiYellow`, `ansiBlue`, `ansiMagenta`, `ansiCyan`, `ansiWhite` and the same with `Bright` (`ansiBrightBlack` to `ansiBrightWhite`), and `ansiCode` (the escape codes themselves). Any left out use the `text` colour, except `macro`, which uses the `preprocessor` colour, `escape`, which uses the `string` colour, `ansiCode`, which uses a darker `comment` colour, and the bracket and 16 ANSI colours, which use VS Code's. `background` is optional: without it the editor keeps the app's background, unless the set is used in the other mode, when it's white for a light set and dark grey for a dark one.

## Adding or changing a language
Each language is a JSON file. RadPad loads them at startup from two folders:

1. `Languages` next to `RadPad.exe`: the built-in definitions, replaced when the app is updated.
2. `%LOCALAPPDATA%\RadPad\Languages`: your own. **Format > Language > Open language folder** opens it.

To add a language, create a `.json` file in your folder. To change a built-in one, copy its file into your folder and edit the copy. A definition with the same `name` replaces the built-in one, so updates won't overwrite your changes. Use **Format > Language > Reload languages** to apply edits without restarting. Files that can't be loaded are listed in a message, with the reason.

Example:
```json
{
  "name": "Kotlin",
  "extensions": ["kt", "kts"],
  "keywords": "as break class continue do else false for fun if in interface is null object package return super this throw true try typealias val var when while",
  "types": ["Any", "Boolean", "Int", "Long", "Double", "String", "List", "Map", "println"],
  "typeDeclarations": ["class", "interface", "object"],
  "lineComments": ["//"],
  "blockComment": ["/*", "*/"],
  "strings": "\"'"
}
```

Lists such as `keywords` can be either an array of strings or a single string of words separated by spaces. All fields except `name` are optional.

| Field | Meaning |
|---|---|
| `name` | Name shown in the menus. Required, and used to match definitions across folders. |
| `extensions` | File extensions without the dot, e.g. `["py", "pyw"]`. |
| `fileNames` | Whole file names that use this language, e.g. `["Makefile"]`. |
| `tokenizer` | `code` (default) for languages described by the fields below. `markup`, `css`, `batch`, `ini`, `markdown` and `ansi` select the built-in XML/HTML, CSS, batch file, INI, Markdown and ANSI colour code tokenizers, which only use `keywords` (batch) and `scriptLanguage` / `styleLanguage` (markup). |
| `keywords` | Words coloured as keywords. |
| `types` | Words coloured as types, such as built-in types and functions. |
| `typeDeclarations` | Words that declare a type, such as `class` and `struct`. The name after one (skipping keywords, as in `enum class Color`) is coloured as a type everywhere it's used in the file. Types declared in other files aren't recognised. |
| `macros` | Well-known macros, coloured as macros, such as `NULL`, `assert` and `__FILE__`. |
| `upperCaseMacros` | `true` to colour every ALL_CAPS word (such as `MAX_PATH`) as a macro, for macros defined in headers. This also catches all-caps constants. Off for every built-in language. |
| `bangMacros` | `true` for Rust-style `name!` macros. |
| `ignoreCase` | `true` to match keywords and types regardless of case. |
| `lineComments` | Markers that start a comment running to the end of the line, e.g. `["//"]`. A marker that's a word, such as VBScript's `rem`, only counts as a whole word, in any case with `ignoreCase`. |
| `lineStartComments` | Markers that start a comment only at the start of a line (after any indentation), e.g. `[";"]` in Inno Setup scripts, where `;` also separates values within a line. |
| `blockComment` | Start and end markers of block comments, e.g. `["/*", "*/"]`. |
| `strings` | Characters that delimit single-line strings. Default `"\""`; use `""` for none. |
| `multilineStrings` | Characters that delimit strings that can span lines, e.g. `` "`" `` for JavaScript template strings. |
| `escape` | Escape character inside strings. Default `"\\"`; use `""` for none. |
| `charLiterals` | `true` for C-style character literals such as `'a'` and `'\n'`. |
| `preprocessor` | `true` to colour lines starting with `#` as preprocessor directives. The name after `#define` or `#undef` is coloured as a macro everywhere it's used in the file, and code between `#if 0` and its `#else`, `#elif` or `#endif` is shown as a comment. |
| `rawStrings` | `true` for C++ raw strings `R"(...)"`. |
| `verbatimStrings` | `true` for C# verbatim strings `@"..."`. |
| `tripleQuotedStrings` | `true` for Python `"""..."""` and `'''...'''` strings. |
| `longBrackets` | `true` for Lua long strings `[[...]]` and `[==[...]==]`, and long comments after the line comment marker (`--[[...]]`). |
| `annotations` | `true` to colour `@name` decorators and annotations. |
| `attributes` | `true` to colour C and C++ attributes such as `[[nodiscard]]` and `[[deprecated("reason")]]` as annotations, with strings inside them still coloured as strings. An attribute must end with `]]` before any `;`, `{` or `}`. |
| `powerShellSyntax` | `true` for PowerShell `$variables`, `-Parameters` and `Verb-Noun` commands. |
| `objectKeys` | `true` to colour JSON object keys differently from other strings. |
| `scriptLanguage`, `styleLanguage` | Markup only: names of the languages used inside `<script>` and `<style>` elements. |

Colours come from the token kinds (keyword, type, string, comment and so on) and the colour theme. They can't be set per language.

## External tools
The **Tools** menu runs other programs on the current file. They're listed in `%LOCALAPPDATA%\RadPad\tools.json`; **Tools > Edit tools** opens it in a tab, creating it with a few examples the first time (Show in Explorer, Command prompt here and Search Google). Saving it updates the menu straight away, and mistakes are reported in a message.

```json
{
  "tools": [
    { "name": "Open in VS Code", "command": "code", "arguments": "--goto \"$(FilePath):$(Line):$(Column)\"" },
    { "name": "Python", "glyph": "E943", "tools": [
      { "name": "Run script", "command": "cmd.exe", "arguments": "/k python \"$(FileName)\"" },
      { "name": "Run tests", "command": "cmd.exe", "arguments": "/k python -m pytest" }
    ] },
    { "name": "Show in Explorer", "command": "explorer.exe", "arguments": "/select,\"$(FilePath)\"", "saveFirst": false },
    { "name": "Lint", "command": "ruff", "arguments": "check \"$(FileName)\"", "output": "panel" },
    { "name": "Terminal here", "command": "pwsh", "arguments": "-NoLogo", "output": "terminal", "saveFirst": false }
  ]
}
```

| Field | Meaning |
|---|---|
| `name` | Text in the Tools menu. Required. |
| `command` | The program to run: a full path, or a name Windows can find (on the `PATH` or registered with Windows). Batch files and documents work too. Required. |
| `arguments` | The command line passed to it. Without it, the tool gets the file's path in quotes. |
| `workingDirectory` | The folder to start in. Without it, the file's folder. |
| `saveFirst` | `true` (the default) saves unsaved changes first, so the tool sees what's on screen; `false` runs on the file as last saved. |
| `icon` | Optional. An image file (`.png`, `.ico` …), a program, or `"file,index"` for one of the icons in an `.exe` or `.dll`, such as `"shell32.dll,4"`. Environment variables like `%ProgramFiles%` work. Without it, the menu shows the icon of the program `command` runs. A `.cmd` launcher in a `bin` folder beside its app (as VS Code installs) shows the app's icon. |
| `glyph` | Optional. A symbol from Windows' Segoe Fluent Icons font instead of an icon, as a character code such as `"E756"`. |
| `tools` | Makes the entry a folder: a submenu of the tools (and folders) listed here, instead of a tool with a `command`. A folder can have an `icon` or `glyph`. |
| `output` | `"panel"` runs the tool without a window and shows what it writes in the output panel (see below). `"terminal"` runs it in a new [Windows Terminal](https://aka.ms/terminal) tab with the default profile, for command-line tools; the `command` must then be a program or batch file. Terminal's `closeOnExit` setting decides whether the tab closes when the tool ends; to keep a tool's output on screen whatever it says, run the tool with `cmd.exe` and `/k`. Without it, the tool runs in its own window as usual. |
| `errorPattern` | Optional, with `"output": "panel"`. A regular expression that finds a file name (group 1), line (group 2) and optionally column (group 3) in a line of output, for tools whose messages the built-in patterns don't recognise. |
| `outputEncoding` | Optional, with `"output": "panel"`: `"utf-8"`, `"oem"` (the console code page, used by `cmd` and older tools) or `"ansi"`. Without it, output is read as UTF-8 until something that isn't valid UTF-8 appears, then as the console code page. |

`command`, `arguments` and `workingDirectory` can use `$(FilePath)` (the full path), `$(FileDir)` (its folder), `$(FileName)`, `$(FileNameNoExt)`, `$(Line)` and `$(Column)` (the cursor's position).

`$(SelectedText)` is the selected text, with line breaks turned into spaces, and `$(SelectedTextUrl)` is the same text encoded for a web address. A tool using either does nothing but say so in the status bar when no text is selected. A `command` can be a web address, which opens in the default browser:

```json
{ "name": "Search Google", "glyph": "E721", "command": "https://www.google.com/search?q=$(SelectedTextUrl)", "arguments": "", "saveFirst": false }
```

To type something in when the tool runs, use `$(Prompt)`, or `$(Prompt:label)` to choose the box's label. Before the tool starts, RadPad asks for the text in a dialog with one box per label (a label used twice gets the same text both times). Cancel doesn't run the tool. A box starts with what was typed for it last time the tool ran in this session, or empty; to start it with the selected text, give it a default (below). The text is put in as typed, so add quotes around the placeholder if it may contain spaces:

```json
{ "name": "Search in file", "command": "findstr", "arguments": "/n /i \"$(Prompt:Search for)\" \"$(FileName)\" nul", "output": "panel" }
```

To start a box with a value of your own, add it after `=`: `$(Prompt:label=default)`, or `$(Prompt=default)` without a label. The default can use the other placeholders, so `$(Prompt:Search for=$(SelectedText))` starts with the selected text each time. A box with a default starts with it rather than what was typed last time, unless the default comes out empty (with nothing selected, say). A prompt whose default is the selection doesn't need text to be selected for the tool to run:

```json
{ "name": "Search in file", "command": "findstr", "arguments": "/n /i \"$(Prompt:Search for=$(SelectedText))\" \"$(FileName)\" nul", "output": "panel" }
```

An untitled document is saved before a tool runs if the tool uses a `$(File…)` placeholder (as it does without `arguments`) or has `saveFirst` on, as there's no file to give it otherwise. Other tools, such as Search Google, run without saving it.

### Output panel
A tool with `"output": "panel"` runs through `cmd.exe` with no window and nothing on its input, so it can't wait for typing. Its output appears in a panel above the status bar, errors (what it writes to its error stream) in red, followed by its exit code and how long it took. **View > Output panel** (F8) shows or hides the panel, and dragging its top edge or its heading resizes it; both are remembered. While a tool runs, **Stop** ends it and anything it started. Only one tool runs in the panel at a time: starting another asks whether to stop the first.

Colours a tool sets with ANSI escape codes are shown as a terminal would: the codes are taken out and the text after a colour code takes that colour, from the colour theme's 16 ANSI colours (see Colour themes; a theme made only for the other light or dark mode uses Visual Studio's instead, as the panel keeps the app's background). Only the text colour is shown, as for Log files. Many programs only write colours to a console, not to the panel; they usually have an option to write them anyway, such as `--color=always`, or follow `FORCE_COLOR=1`.

Double-clicking a line of output, or pressing Enter on it, opens the file it names at that line and column. RadPad recognises `file(line,column):` (Microsoft compilers and MSBuild), `file:line:column:` (gcc, clang, Rust, TypeScript, `grep -n` and many others) and Python's `File "file", line n`, plus the tool's own `errorPattern`. A relative file name is looked for in the folder the tool ran in, then beside the current file. If neither exists, the status bar says so. The panel keeps about the last million characters of output.

## Crash log

If RadPad hits an unexpected error, it adds a report to `crash.log` in the same folder as `settings.ini` (`%LOCALAPPDATA%\RadPad`, or `%LOCALAPPDATA%\Packages\<package>\LocalState` when installed from the Store), and shows a message box with the error and the log's location before closing. Each report records:
- the time, error message and HRESULT;
- the exe path, RadPad version, build type and compile time, whether it's running from the MSIX package, and the command line;
- the Windows version;
- the Windows App SDK version RadPad was built with and the runtime version it's using;
- where `Microsoft.UI.Xaml.dll` was loaded from: the app folder for self-contained builds, the shared runtime for `ReleaseShared`.

This is the first thing to look at when RadPad fails on another PC. Run `RadPad.exe --test-crash` to check that logging works there: it fails on purpose at startup.

- When a debugger is attached, it breaks into the debugger instead of showing the message box. The report is still written.
- Set the environment variable `RADPAD_NO_CRASH_DIALOG=1` to skip the message box, for example in automated tests.
- Only errors WinUI reports as unhandled are caught. Some failures end the process before RadPad can react, such as a crash in native code or the Windows App Runtime failing to load.
- Unsaved changes are lost, as before.

## Requirements
- Visual Studio 2026 with **Desktop development with C++** and **WinUI application development** (including *C++ WinUI app development tools*)
- Windows 10 1809 or later

## Build and run
Open `RadPad.sln`, choose a platform (x64 / x86 / ARM64), and press F5. NuGet packages restore automatically.
The app is **unpackaged**: it runs straight from the build folder, with no MSIX install. Debug and Release builds are also **self-contained**: the Windows App SDK runtime ships next to `RadPad.exe`.

### Self-contained vs. shared runtime

There are two kinds of build. They come from separate configurations because the setting changes the startup code compiled into the exe.

| Configuration | Windows App SDK runtime | Needs on the target PC |
| --- | --- | --- |
| `Debug`, `Release` | **Self-contained**: the runtime DLLs are copied next to `RadPad.exe` | Nothing |
| `ReleaseShared` | **Framework-dependent**: uses the shared Windows App Runtime installed on the PC, so the output is much smaller | Windows App Runtime **2.7 or a later 2.x** |

The `ReleaseShared` build finds the installed runtime at startup. If no suitable version is installed, it shows a prompt offering to download it. The runtime is shared by all apps that use it and is updated independently of RadPad. Users can install it with Microsoft's Windows App Runtime installer (from the Windows App SDK downloads page), and many PCs already have it.

Pick **ReleaseShared** in Visual Studio's configuration drop-down, or from a command line:

```
msbuild RadPad.sln -p:Configuration=ReleaseShared -p:Platform=x64
```

## Packaging
Every **Release** build also creates `dist\RadPad-<platform>-full.zip` (e.g. `dist\RadPad-x64-full.zip`). It contains a `RadPad` folder with everything needed to run the app, including the Visual C++ runtime DLLs it uses, so it runs on any Windows 10 or 11 PC without installing anything else. Unzip it anywhere and run `RadPad.exe`. The zip, and the installer and MSIX below, have only the files needed to run. The build copies those to `dist\package\<platform><configuration>\RadPad` (e.g. `dist\package\x64Release\RadPad`) and makes them from there. They leave out debug symbols and other build by-products, the WebView2 files (RadPad doesn't use WebView2), and the parts of the Windows App SDK runtime for features RadPad doesn't use: WinUI's date and time pickers, the metadata for SDK APIs such as notifications, background tasks, app lifecycle, file pickers and deployment, and restarting the app. The self-contained build also leaves out the bootstrapper, which only the framework build uses to find the shared runtime. WinUI's translations stay in, so its built-in text, such as the editor's right-click menu, follows the Windows display language. These are listed in `PackageExclude` in `RadPad.vcxproj`; if RadPad starts using one of those features, take its files off the list (and out of `[InstallDelete]` in `installer\RadPad.iss`, which removes them when upgrading an earlier install). The Windows App SDK comes as separate NuGet packages, and RadPad references only the ones it needs (see `packages.config`), so the SDK's Windows AI, widgets and other parts aren't built at all.

A **ReleaseShared** build creates `dist\RadPad-<platform>.zip` and `dist\RadPad-<platform>-setup.exe` instead, which need the Windows App Runtime (see above), and the Store's MSIX (see below).

GitHub builds Release and ReleaseShared, x64 and ARM64, on every push and pull request (`.github/workflows/build.yml`). Each run's page lists the zips and installers, and for ReleaseShared the MSIX files, as artifacts. Each file is its own artifact, so downloading one gives the file itself, not a zip containing it. To publish a release, set the version in `RadPad/Version.h`, rename the Unreleased section of `CHANGELOG.md` to that version (`## 1.2.3`), commit, then tag and push the tag (`git tag v1.2.3`, `git push origin v1.2.3`): the build then creates a GitHub release with that section as its notes and the zips and installers attached. It fails if the tag doesn't match `Version.h` or `CHANGELOG.md` has no section for the version. A version with a pre-release label, such as `v1.1.0-beta`, is published as a GitHub pre-release.

If [Inno Setup 6.3 or later](https://jrsoftware.org/isinfo.php) is installed, a Release build also creates an installer, `dist\RadPad-<platform>-full-setup.exe`, from `installer\RadPad.iss`. It:

- installs for the current user without administrator rights, into `%LOCALAPPDATA%\Programs\RadPad` (or for all users, if chosen);
- adds a Start menu shortcut, and optionally a desktop shortcut;
- adds RadPad to **Open with** for text files and the file types of the built-in languages, without becoming their default program;
- optionally adds **Edit with RadPad** to every file's right-click menu;
- installs over an earlier version, closing RadPad first, and has an uninstaller (settings in `%LOCALAPPDATA%\RadPad` are kept);
- takes its version from `RadPad.exe` (set in `RadPad\Version.h`).

To build the installer by hand after a Release build, run Inno Setup's `ISCC.exe` with the staged files, e.g. from the repository root: `ISCC installer\RadPad.iss /DPlatform=x64 /DSourceDir=%CD%\dist\package\x64Release\RadPad`.

A ReleaseShared build makes `dist\RadPad-<platform>-setup.exe` the same way, for the version that uses the shared Windows App Runtime. It installs to the same place as the self-contained installer, so either one replaces the other: installing one variant over the other uninstalls the other first, so none of its files are left behind. If the PC doesn't have the Windows App Runtime that RadPad was built with, the installer's options include downloading and installing it (about 120 MB), ticked. With that option, clicking Install downloads Microsoft's runtime installer for that release and runs it quietly before installing RadPad. Silent installs do this too, unless `/TASKS` leaves out `runtime`. If the download or install fails, the installer asks whether to install RadPad anyway; silent installs go ahead. Without the runtime, RadPad offers the download when it starts. The build reads the runtime release, its package name and the minimum version from the Windows App SDK's Runtime NuGet package, named by `WindowsAppSdkRuntimePackage` in `RadPad.vcxproj`, so update that property when you update the SDK.

Build options:

- `/p:CreateZipPackage=false` skips the zip, and `/p:CreateZipPackage=true` makes one from another configuration.
- `/p:CreateInstaller=false` skips the installer, and `/p:InnoSetupCompiler=<path to ISCC.exe>` uses an Inno Setup installed somewhere unusual.
- `/p:CreateMsix=false` skips the MSIX.
- The steps are the `CopyVCRuntime`, `CreateZipPackage`, `CreateInstaller` and `CreateMsix` targets at the end of `RadPad.vcxproj`.

For the Microsoft Store, a ReleaseShared build also packages the app as `dist\RadPad-<platform>.msix`, using `tools\MakeMsix.ps1` and the manifest in `installer\msix\AppxManifest.xml`. The package holds the framework build, about 1 MB, and declares a dependency on Microsoft's Windows App Runtime package, which Windows and the Store install with RadPad when the PC doesn't have it. The build passes the package name and minimum version, read from the Windows App SDK it was built with. Inside the package, the bootstrapper does nothing, as the dependency already provides the runtime. It needs the identity values from the app's Product identity page in Partner Center, set as `MsixIdentityName`, `MsixPublisher` (`CN=...`) and `MsixPublisherDisplayName` in `RadPad.vcxproj` or passed with `/p:`; until then no MSIX is built. The script can also be run by hand after a ReleaseShared build: `powershell -File tools\MakeMsix.ps1 -IdentityName <name> -Publisher "CN=..." -PublisherDisplayName <name> -RuntimePackage Microsoft.WindowsAppRuntime.2 -RuntimeMinVersion 2.7.0.0 [-Platform x64] [-OutputDir <folder>]`. It packages the files the build staged, and refuses a self-contained build. The Store signs the package, so it needn't be signed. When installed from the Store, RadPad keeps its settings in its package's data folder (`%LOCALAPPDATA%\Packages\<package>\LocalState`) rather than `%LOCALAPPDATA%\RadPad`, and Windows removes them on uninstall. The package turns off Windows' redirection of writes to AppData, so files RadPad creates there (other programs' configuration, say) go to the real location; this uses the restricted `unvirtualizedResources` capability, which Partner Center asks you to justify when submitting.

The version is set in `RadPad/Version.h`, and only there. It's used for the exe's version (shown in Explorer under Properties > Details), the About box and the installer. `RADPAD_VERSION_PRERELEASE` adds a label such as `-beta` (`""` for a release); the version resource's numbers and the MSIX version are numbers only, so they leave it out.

## Source layout
| File | Purpose |
|---|---|
| `MainWindow.xaml` / `.h` / `.cpp` | The main window's layout and class; `MainWindow.xaml.cpp` has start-up, keyboard handling, the title and status bar, editor settings, zoom, drag and drop and settings |
| `MainWindow.<area>.cpp` | The rest of `MainWindow`, one file per area: `Documents`, `Tabs`, `RecentFiles`, `Commands`, `Editing` (indentation, brackets, paste, undo), `Find`, `Highlighting` (also languages and colour themes), `Overlay` (whitespace, invisible character and wrap markers), `Tools`, `Output` (the output panel), `Session` (autosaving and restoring tabs) and `Dialogs` |
| `MainWindowHelpers.h` | Constants and helper functions shared by the `MainWindow*.cpp` files |
| `TextFile.h` / `.cpp` | File loading and saving, encoding and line-ending handling |
| `CrashLog.h` / `.cpp` | Writes unhandled-error reports to `crash.log` and shows the error message box |
| `Instance.h` / `.cpp` | Sends command-line files to a window already open on the current virtual desktop |
| `Syntax.h` / `.cpp` | Loads the language definitions, detects a file's language and tokenizes text for highlighting |
| `SyntaxCode.cpp`, `SyntaxMarkup.cpp`, `SyntaxSimple.cpp`, `SyntaxMarkdown.cpp` | The tokenizers: code (driven by the definitions), XML/HTML and CSS, batch and INI, and Markdown. `SyntaxInternal.h` has what they share |
| `Languages/*.json` | The built-in language definitions, copied to the output's `Languages` folder |
| `Themes.h` / `.cpp` | Loads the colour themes and picks the colours for the app's light or dark mode |
| `Themes/*.json` | The built-in colour themes, copied to the output's `Themes` folder |
| `Tools.h` / `.cpp` | Loads the user's external tools and runs them on the current file |
| `App.xaml` / `.cpp` | Application entry point |
| `RadPad.ico` / `RadPad.rc` | App icon (16–256 px), compiled into the exe and set on the window |
| `tools/MakeIcon.ps1` | Draws the icon. Run `powershell -File tools/MakeIcon.ps1 -OutIco RadPad/RadPad.ico` after changing it, and copy its 256-pixel preview (`-PreviewDir <folder>`, `icon_256.png`) to `docs/icon.png` for this README |
| `Version.h` | RadPad's version number, used by the exe's version resource, the About box and the installer |
| `installer/RadPad.iss` | The Inno Setup installer script, built after a Release or ReleaseShared build if Inno Setup is installed |

## How highlighting works
Each tab's editor is a `RichEditBox` used as a plain-text editor. After each edit, `Syntax.cpp` tokenizes the whole document, then `MainWindow` recolours only the characters whose colour changed, and only in and near the visible part of the document. More is coloured as you scroll. Colouring a range is slow in RichEdit, so this keeps typing and opening large files responsive.

RichEditBox's own undo is turned off because it also records formatting changes, which would make Ctrl+Z undo colours. `MainWindow` keeps its own undo history of text edits instead, grouping typing and deletions by word. For the same reason, paste always inserts plain text.
