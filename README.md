# PrimeEdit

**A fast, native text editor for Linux, in the spirit of Notepad++.**

PrimeEdit is a C++ editor built on Qt 6, with the Scintilla editing engine and Lexilla syntax highlighting (the same engine Notepad++ uses). It handles everything from quick edits to multi-hundred-megabyte log files, and adds multi-cursor editing, split views, Git marks and optional language-server support, in one lightweight native application.

![PrimeEdit 1.1.0 editing a C++ file in the Notepad++ theme](docs/images/screenshot.png)

**Latest release: [1.2.2](https://github.com/MANZOORAHMED611/prime_edit/releases/tag/v1.2.2)** — see the [release notes](RELEASE_NOTES.md).

---

## Why PrimeEdit

Linux has no native equivalent of Notepad++. VS Code is an Electron IDE, gedit is a basic notepad, Kate is tied to KDE, and Notepad++ itself runs only under Wine. PrimeEdit aims to close that gap: Notepad++'s commands and shortcuts, as a native Linux application.

---

## Install

### .deb (Ubuntu 22.04, x86_64)

Download `prime-edit_1.2.2_amd64.deb` from the [1.2.2 release](https://github.com/MANZOORAHMED611/prime_edit/releases/tag/v1.2.2), then:

```bash
sudo apt install ./prime-edit_1.2.2_amd64.deb
```

The package is built for Ubuntu 22.04 (it depends on `libicu70`). On other distributions, build from source.

**Upgrading from 1.0.x:** save every untitled or modified tab first, quit PrimeEdit, and copy `~/.local/share/PrimeEdit/PrimeEdit/sessions/unsaved/` somewhere safe. Sessions, drafts, settings and macros carry over unchanged.

### Build from source

**Requirements:** Qt 6.2 or later (Core5Compat included), CMake 3.16+, a C++17 compiler.

```bash
# Ubuntu 22.04
sudo apt install qt6-base-dev libqt6svg6-dev libqt6core5compat6-dev libgl-dev libicu-dev cmake build-essential
# Ubuntu 24.04: replace libqt6core5compat6-dev with qt6-5compat-dev

git clone https://github.com/MANZOORAHMED611/prime_edit.git
cd prime_edit
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/PrimeEdit
```

Run the tests with `cd build && ctest`. More detail, including other distributions, is in [BUILD.md](BUILD.md).

---

## Features

### Editing
- Scintilla editing engine with unlimited undo and redo
- Line numbers, current-line highlight, bookmark and change margins
- Code folding that follows each language (in C and C++ the closing-brace line folds with its block, as in Notepad++)
- Column (block) selection with Alt+drag, and a Column Editor
- Whitespace and end-of-line markers, indent guides, word wrap, zoom
- With word wrap on, Home and End stop at the wrapped row first, as in Notepad++
- Bookmarks (Ctrl+F2) that move with their lines as you edit

### Notepad++ commands
- **Line operations:** sort (lexicographic, ignoring case, locale, integers, decimals, by length; ascending or descending), reverse, randomize, remove duplicate or empty lines, insert a blank line above or below
- **Blank operations:** trim trailing, leading or both; EOL to space; remove unnecessary blanks and line ends
- **EOL conversion** to Windows, Unix or Macintosh line endings
- **Case:** Proper Case, Sentence case, iNVERT cASE, ranDOM cASE
- **Comments and indent:** single-line and block comment or uncomment, using each language's comment marks
- **Tools:** MD5, SHA-1, SHA-256 and SHA-512; Base64 and URL encode and decode; ASCII to hex and back
- **Insert:** date and time; copy the file's full path, name or folder
- **Command line:** `-nN -cN -pN -lLANG -ro`, alongside `--line`, `--column`, `--position`, `--language` and `--read-only`

### Multi-cursor editing
- Alt+Click adds a cursor; Ctrl+D selects the next match; Ctrl+Shift+L selects every match
- Typing and deleting act on every cursor at once, and undo as one step

### Folder pane
- File > Open Folder..., `prime-edit <folder>` or dragging a folder onto the window shows it as a tree on the left (Notepad++ "Folder as Workspace")
- A single click opens a file in an italic preview tab, which the next click replaces; a double-click, Enter, an edit or a save keeps it
- Git markers for each file, read in the background; the folder is remembered with the session
- Right-click menu: New File, New Folder, Rename (F2), Move to Trash (Delete), Copy Path, Copy Relative Path, Open Containing Folder, Find in Files; PrimeEdit never deletes permanently, and open tabs follow renames

### Split views
- Vertical or horizontal split (View menu); Move to Other View moves a tab between the two
- F6 switches focus between the views

### Large files
- Files up to 20 MB: full editing, syntax highlighting and folding
- 20–50 MB: editable, without highlighting or folding
- Over 50 MB: the whole file opens read-only, and you can scroll to the very end. A 500 MB file opens in about 3.1–3.4 seconds
- Files with lines too long to edit (minified JSON, for example) open read-only with a notice

### Search
- Find, Replace, Find in Files and Mark in one tabbed dialog
- Normal, Extended (`\n \t \xNN`) and Regex modes; "In selection"; Replace All in All Opened Documents
- Incremental search (Ctrl+I) and a 20-entry history
- Find All in the current document or all open documents, with a dockable results panel grouped by file

### Syntax highlighting
- 96 languages: 77 through Lexilla's lexers, 19 through PrimeEdit's own JSON definitions
- Detection by file extension, shebang line and content
- Highlighting follows the theme and updates live when you switch

### Language servers (optional)
- Go to definition (F12), find references (Shift+F12), rename (F2), hover documentation, inline diagnostics and completions
- Configure servers per language in `lsp-servers.json` (see [Language servers](#language-servers))
- For C and C++, a server starts only inside a project (a `compile_commands.json` or `compile_flags.txt` nearby), so loose files show no false errors

### Git
- Margin marks for added, modified and deleted lines
- Commit dialog with staging, branch switching, and the current branch in the status bar
- When a file changes on disk, a bar offers Reload or Keep mine; PrimeEdit never reloads silently

### Sessions, recovery and macros
- Open files, cursor positions, folds and bookmarks restored at startup
- Unsaved and untitled tabs are cached every 30 seconds and on close, and restored on the next launch
- One instance per profile: launching again opens the files in the running window
- Damaged settings, session or macro files are set aside as `.corrupt-<date-time>` copies, never overwritten
- Macro record, stop and playback (F9, Shift+F9, F10), saved to and loaded from files

### Encoding and saving
- UTF-8, UTF-16 and UTF-32 with or without BOM, plus 46 legacy code pages (Encoding > Character Sets)
- Whole-file charset detection; byte-order marks kept on save
- Files that don't decode exactly open read-only, with Reopen with Encoding
- Conversions and saves that would lose characters ask first, showing how many and where
- Line-ending detection and conversion (LF, CRLF, CR)
- Atomic saves: a failed save leaves the file, and the tab's modified state, untouched
- Files you have no permission to write to open read-only; Save As to another file still works

### Interface
- 9 built-in themes: Notepad++, Default Light, Default Dark, Olive, Monokai, Dracula, Nord, Solarized Light, Solarized Dark; the Style Configurator (Settings menu) to edit theme colours, with JSON import and export
- Flat tabs with file-type icons, close buttons and a modified marker; 24 px toolbar icons that stay sharp on HiDPI screens
- Document Map, Function List (15 languages), file explorer, integrated terminal (Ctrl+') and command palette (Ctrl+Shift+P)
- Printing with line numbers, headers, footers and syntax colours
- Colour emoji when the Noto Color Emoji font is installed

### Markdown
- Markdown Preview (Ctrl+Shift+M) cycles each `.md` tab through source, side-by-side live preview, and rendered only (Esc returns to source)
- GitHub dialect: tables, task lists, fenced code, strikethrough. Web links open in your browser; links to local files open in PrimeEdit; documents never reach the network
- Outline panel (Ctrl+Shift+H, off by default): a heading tree that jumps to each section

### Plugins
- C++ shared-library API (`EditorAPI`): buffer, file, UI and settings access
- Events for file opened, saved and closed, text changed and cursor moved
- Plugin manager dialog; a plugin that fails to initialise is unloaded and reported, and the editor carries on

### Remote files
- SSH/SCP connection manager and remote file browser; changes upload on save
- Strict host-key checking by default

### AI-assisted editing (optional)
Select text and press **Ctrl+Shift+E** to send it to an LLM endpoint you configure: local Ollama or any OpenAI-compatible API. An inline diff shows the proposed change; press **A** to accept or **Esc** to discard. Nothing is sent unless you configure an endpoint and press the shortcut.

---

## Keyboard shortcuts

Shortcuts follow Notepad++ wherever PrimeEdit has the same command.

### File

| Action | Shortcut |
|--------|----------|
| New | Ctrl+N |
| Open | Ctrl+O |
| Open Remote | Ctrl+Shift+O |
| Save | Ctrl+S |
| Save As | Ctrl+Alt+S |
| Save All | Ctrl+Shift+S |
| Reload from Disk | Ctrl+Shift+R |
| Close | Ctrl+W |
| Print | Ctrl+P |

### Edit

| Action | Shortcut |
|--------|----------|
| Undo | Ctrl+Z |
| Redo | Ctrl+Y or Ctrl+Shift+Z |
| Cut / Copy / Paste | Ctrl+X / Ctrl+C / Ctrl+V |
| Select All | Ctrl+A |
| Duplicate Line | Ctrl+Shift+D |
| Delete Line | Ctrl+Shift+K |
| Move Line Up / Down | Alt+Up / Alt+Down |
| Insert Blank Line Above / Below | Ctrl+Alt+Enter / Ctrl+Alt+Shift+Enter |
| Toggle Comment | Ctrl+/ |
| Single Line Comment | Ctrl+K |
| Block Comment | Ctrl+Shift+Q |
| Proper Case / Sentence case | Alt+U / Ctrl+Alt+U |
| iNVERT cASE | Ctrl+Alt+I |
| Column Editor | Alt+C |

### Multi-cursor

| Action | Shortcut |
|--------|----------|
| Add Cursor | Alt+Click |
| Select Next Occurrence | Ctrl+D |
| Select All Occurrences | Ctrl+Shift+L |
| Back to One Cursor | Esc |

### Search and navigation

| Action | Shortcut |
|--------|----------|
| Find | Ctrl+F |
| Replace | Ctrl+H |
| Find Next / Previous | F3 / Shift+F3 |
| Select and Find Next / Previous | Ctrl+F3 / Ctrl+Shift+F3 |
| Find in Files | Ctrl+Shift+F |
| Incremental Search | Ctrl+I |
| Go to Line | Ctrl+G |
| Go to Matching Brace | Ctrl+B |
| Select All between Matching Braces | Ctrl+Alt+B |
| Go to Definition | F12 |
| Find References | Shift+F12 |
| Rename Symbol | F2 |

### Bookmarks

| Action | Shortcut |
|--------|----------|
| Toggle Bookmark | Ctrl+F2 |
| Next Bookmark | Ctrl+Shift+F2 |
| Previous Bookmark | Ctrl+Alt+F2 |

### View

| Action | Shortcut |
|--------|----------|
| Split Vertical | Ctrl+\\ |
| Split Horizontal | Ctrl+Shift+\\ |
| Close Split | Ctrl+Alt+\\ |
| Focus Other View | F6 |
| Next / Previous Tab | Ctrl+PageDown / Ctrl+PageUp |
| Terminal | Ctrl+' |
| Command Palette | Ctrl+Shift+P |
| Markdown Preview | Ctrl+Shift+M |
| Markdown Outline | Ctrl+Shift+H |
| Full Screen | F11 |
| Distraction-Free | Ctrl+Shift+F11 |
| Zoom In / Out / Reset | Ctrl++ / Ctrl+- / Ctrl+0 |

### Macros, Git and AI

| Action | Shortcut |
|--------|----------|
| Start Recording | F9 |
| Stop Recording | Shift+F9 |
| Play Macro | F10 |
| Git Commit | Ctrl+Shift+G |
| Evaluate Selection (AI) | Ctrl+Shift+E |

---

## Language servers

Create `~/.config/PrimeEdit/PrimeEdit/lsp-servers.json`:

```json
{
  "cpp": {
    "command": "clangd",
    "args": []
  },
  "python": {
    "command": "pylsp",
    "args": []
  },
  "rust": {
    "command": "rust-analyzer",
    "args": []
  }
}
```

---

## Where PrimeEdit keeps its files

| What | Location |
|------|----------|
| Settings | `~/.config/PrimeEdit/PrimeEdit/settings.json` |
| Language servers | `~/.config/PrimeEdit/PrimeEdit/lsp-servers.json` |
| AI endpoint | `~/.config/PrimeEdit/PrimeEdit/eval-endpoint.json` |
| Sessions and unsaved tabs | `~/.local/share/PrimeEdit/PrimeEdit/sessions/` |
| Imported themes | `~/.local/share/PrimeEdit/PrimeEdit/themes/` |
| Plugins | `~/.config/PrimeEdit/PrimeEdit/plugins/`, `~/.local/share/PrimeEdit/PrimeEdit/plugins/` or `/usr/lib/prime-edit/plugins/` |

---

## Known limitations

- Right-to-left paragraphs are laid out left to right (Arabic is shaped and joined, but bidi layout is not supported)
- Files over 50 MB are read-only
- Clone to Other View is not available yet
- Linux only

---

## Contributing

Bug reports and pull requests are welcome. Every bug fix comes with a test that fails before the fix; run `ctest` in your build folder before opening a pull request.

---

## License

PrimeEdit is released under the [MIT License](LICENSE). It includes Scintilla and Lexilla by Neil Hodgson, under their own licence (`third_party/scintilla/License.txt`, `third_party/lexilla/License.txt`).

Built by [Green Olive Tech LLC](https://greenolivetech.com).
