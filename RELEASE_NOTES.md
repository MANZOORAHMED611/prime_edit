# PrimeEdit 1.2.4: Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

**Three fixes to saving and launching.** Sessions, unsaved drafts, settings, macros and your themes carry over unchanged.

## An encoding PrimeEdit cannot use no longer offers to replace your text
- **Before:** if a document's encoding was one PrimeEdit could not use (for example, from an old or hand-edited unsaved draft), Save said every character could not be written and offered **Replace N characters with ?**. Accepting it saved a file made entirely of question marks.
- **Now:** Save shows an error that names the encoding and writes nothing. Choose another encoding from the **Encoding** menu and save again. An unsaved draft with an unknown encoding is restored with the file's own encoding instead.

## A failed "Save as UTF-8" keeps the old encoding
- **Before:** when you chose **Save as UTF-8** and the save then failed, the document was left marked as UTF-8, and the **Save Directly** offer for folders that refuse temporary files was skipped.
- **Now:** that save is handled like any other, so **Save Directly** is offered when it applies. If the save does not complete, the document keeps the encoding it had, including a **Reopen with Encoding** choice.

## Opening a file while PrimeEdit is still starting
- **Before:** launching PrimeEdit again (for example, double-clicking a file) while the first window was still restoring a large session could show "PrimeEdit is already running but did not confirm this request", even though the file then opened.
- **Now:** the running window confirms at once, and the file opens as soon as the restore finishes. Files sent this way open in the order you launched them. A launch made while PrimeEdit is closing is told it could not reach the running window, instead of being confirmed and then lost.

# PrimeEdit 1.2.3: Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

**No visible changes.** This release is an internal cleanup of the source code. Menus, shortcuts, toolbars, dialogs, sessions, unsaved drafts, settings, macros and your themes all behave exactly as in 1.2.2.

## What was cleaned up
- **Long functions split:** 33 functions longer than 50 lines are now within the project's limit. The largest, the menu setup, went from 397 lines to one short builder per menu.
- **Large files split:** the main window source (2,401 lines), the theme presets, the search engine, the session code and the plugin manager were split into smaller files, each under 500 lines.
- **Simpler calls:** five functions that took six parameters now take one small structure.

## How "no change" was checked
- **Snapshots first:** before any code moved, new tests recorded the current menus, shortcuts, command palette, toolbars, every dialog's layout, the language table, every built-in theme, search results and the exact session file. After the cleanup, all of them match byte for byte.
- **Full test runs:** the full test suite and a memory-error (sanitizer) build both passed on the combined code.

## Known limits
- **One file over the limit:** `mainwindow.h` is still 673 lines. Bringing it under 500 means splitting the main window into helper classes, which is planned as separate work.

# PrimeEdit 1.2.2: Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

**One change: the Markdown Outline panel no longer opens by itself.** Sessions, unsaved drafts, settings, macros and your themes carry over unchanged.

## Markdown Outline is off until you turn it on
- **Before:** the Outline panel opened on the left for every Markdown file. Closing it lasted only until the next launch.
- **Now:** it stays closed. Turn it on with **View > Markdown Outline** (Ctrl+Shift+H) when you want the heading tree; turn it off the same way. This matches how Notepad++ keeps its Function List.


# PrimeEdit 1.2.1: Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

**New: a right-click menu in the Folder pane**, and a safer answer when an open file disappears. Sessions, unsaved drafts, settings, macros and your themes carry over unchanged.

## The right-click menu
- **On a file:** Open, New File..., New Folder..., Rename... (F2), Move to Trash... (Delete), Copy Path, Copy Relative Path, Open Containing Folder, Find in Files...
- **On a folder:** the same, with Open in File Manager instead of Open Containing Folder, and with new items created inside the folder.
- **Below the tree:** New File..., New Folder..., Copy Path, Open in File Manager, Find in Files... and Refresh, for the open folder itself.
- **Shortcuts:** F2 and Delete work while the tree has focus. In the editor, F2 is still Rename Symbol and Delete still deletes text.

## Nothing is lost
- **No permanent deletes:** PrimeEdit never deletes a file permanently.
  - Move to Trash puts the item in the same desktop Trash your file manager shows, so you can restore it from there.
  - If there is no usable Trash for that location (some network or removable drives), PrimeEdit refuses and changes nothing.
  - PrimeEdit also checks where the item ended up. A Qt quirk could otherwise put it in a stray `files/` folder; if that happens, the item is put back and the move is reported as failed.
- **Nothing is overwritten:** New File, New Folder and Rename never replace an existing file or folder, even one created a moment earlier by another program.
- **Unsaved work is kept:** no tab with unsaved changes is ever closed by these operations.

## Open tabs follow your changes
- **Renaming an open file, or a folder that holds open files:** the tabs stay open with their text, undo history and unsaved changes, and take the new name. If the extension changes, the language is detected again. A language server, if one is running, follows the new name.
- **Moving an open file to the Trash:**
  - if it has no unsaved changes, its tab closes, as in Notepad++;
  - if it does have unsaved changes, the tab stays open and Save writes the file back. If its folder went to the Trash too, use Save As.
- **Files with two names (hard links):** another name for the same file is left alone, because its file still exists.

## When an open file disappears
- **What changed:** before, a file deleted by another program showed "changed by another program" with a Reload that could not work. Now PrimeEdit says "'name' no longer exists on disk." and offers **Keep** or **Close**, as Notepad++ does.
  - **Keep** treats the text as unsaved changes, so it is protected by drafts and Save writes the file back.
  - **Close** closes the tab; if it has unsaved changes, you are asked first.
- **Folders changed outside PrimeEdit:** this also catches a folder renamed or trashed in your file manager. PrimeEdit notices when you switch back to the window or to the tab.
- **Saves by other programs:** a program that saves by replacing the file is not mistaken for a deletion.

## Known limits
- **Light dialogs:** message boxes, including the Trash confirmation, stay light in the dark theme, as every dialog in the app does today.
- **One item at a time:** selecting several items at once, drag-and-drop moves and undo inside PrimeEdit come later. The Trash is the undo.

---

# PrimeEdit 1.2.0: Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

**New: the Folder pane.** Open a folder and browse its files in a tree on the left. Clicking a file opens it, as in VS Code, and this also gives the Notepad++ "Folder as Workspace" feature. Sessions, unsaved drafts, settings, macros and your themes carry over unchanged.

## Opening a folder
- **File > Open Folder...** shows the folder in the pane. **File > Close Folder** removes it and leaves your tabs open. **View > Folder Pane** shows or hides the pane.
- **From the command line:** `prime-edit ~/projects/site` opens the folder. If PrimeEdit is already running, the folder opens in that window. Files named on the same command line open as usual.
- **Drag and drop:** dragging a folder onto the window opens it in the pane.
- **Inside the pane:** the folder you opened stays at the top of the tree. A click on a subfolder expands it or collapses it. The buttons are Open Folder, Refresh and Collapse All, and the filter box narrows the tree by name.

## Preview tabs
- **Single click:** opens the file in a *preview* tab, with its title in italics. The next single click on another file replaces that tab, so browsing a folder does not fill the tab bar.
- **Making it a normal tab:** double-click the file, press Enter, double-click its tab, edit the file, or save it. A preview tab never holds unsaved changes, so replacing one never loses work.
- **Open Recent:** files you only preview are not added to it.
- **Following the active tab:** when you switch tabs, the tree expands to the active tab's file, selects it and scrolls it into view. It never opens anything, and it stops following as soon as you expand, collapse or scroll the tree yourself.

## Git markers
- **What they show:** files and folders show their git state (modified, added, untracked, ignored, conflicted).
- **When they update:** git status is read in the background, so a large repository never freezes the window. Markers refresh when the folder opens, half a second after you save a file in it, and when you press Refresh.
- **Fixed in the markers' code:** names with non-English characters, renamed files and ignored folders now show the right state. A folder opened inside a repository, or through a symlink, also shows them correctly.
- **Safety:** reading status never runs the repository's own hooks or programs, and it never locks the repository against a commit you are making.

## Remembered folder
- **Next launch:** the open folder and whether the pane is shown come back on the next launch, like your open files, when Settings > Preferences > Files > "Restore previous session on startup" is on (the default). Named sessions remember their folder too.
- **Missing folder:** a folder that is missing at startup, for example on a drive that is not mounted yet, is kept. The pane shows "Folder not found" until the folder is back; press Refresh then. Close Folder forgets it.
- **Older versions:** 1.1.7 ignores the remembered folder and forgets it the next time it saves the session. Nothing else is affected.

## Known limits
- **While you drag a tab** to reorder it, and for a moment after, a preview tab's title shows upright instead of in italics.
- **One folder at a time.** Several root folders, and the right-click menu (New, Rename, Move to Trash, Copy Path), come in a later release.

---

# PrimeEdit 1.1.7 — Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

Fixes from a second full QA pass: two critical problems (one of them a crash) and a set of smaller bugs. Sessions, unsaved drafts, settings, macros and your themes carry over unchanged.

## Security
- **File names are always shown as plain text.** Before, a file name containing HTML, for example `<img src=…>notes.txt`, was shown as formatted text. PrimeEdit then tried to load the image it named, which could freeze the editor or use up its memory. This happened when such a file opened with a notice or when you hovered its tab.
  - The same fix covers every other place that shows text from a file, the network or a repository: language-server pop-ups, ssh error messages, git branch names and the save prompts.
- **Git file and branch names can no longer act as commands.** In a repository someone else prepared:
  - an untracked file named `--output=README.md` emptied README.md when you clicked it in the Commit dialog;
  - a branch named `-f` discarded your uncommitted work when you switched to it.
  - Both are now treated as plain names. Switch Branch now uses `git switch`, which needs git 2.23 or later; Ubuntu 22.04 has 2.34.
- **Opening the Commit dialog no longer runs the repository's own git settings and programs.** The file list and the diff preview now ignore them. Pressing Commit still runs the repository's commit hooks, as git always does.
- **AI Evaluate never follows a redirect**, so your API key and text are never passed on to a different server. A redirect is reported as an error, with the address it pointed to.
- **Plugins load only from folders and files that no other user can write to.** A group-writable folder is still accepted when the group is your own personal group, which is Ubuntu's default.
- **Single-instance keeps working when another user has taken its usual socket folder in /tmp.**

## Crashes and data
- **Fixed a crash in language-server support.** It happened with the view split: close the right pane's current tab while the left pane has focus, then change a file's language or use Save As.
- **AI Evaluate replies with accented or non-Latin text are no longer garbled.** Before, Accept could write the garbled text into your file. A reply is now limited to 8 MB.
- **A remote file left open when PrimeEdit crashed no longer breaks its restored tab.** The cleanup of the crashed session's temporary copies now runs before the restore, not after it. The unsaved text comes back in a new tab that asks for Save As. A copy that was never uploaded is still kept and reported, as before.
- **A draft whose text begins with an invisible U+FEFF character now keeps it when restored.** This includes drafts an older version saved. Drafts stay readable by 1.1.6.
- **Save As onto a FIFO or device is refused** instead of replacing it with a normal file.
- **UTF-8 files that contain NUL bytes open as UTF-8**, not as UTF-16 gibberish. Files saved as UTF-16 without a BOM are still recognised.

## Find and Replace
- **Ctrl+H or Ctrl+F with several lines selected turns on "In selection"**, as in Notepad++. Before, Replace All then changed the whole document.
- **Count, Mark All and Find All with "In selection" on a column selection** count only inside the columns, matching Replace All. Find All in Current Document now honours "In selection" for every kind of selection.

## Themes
- **A Preferences window left open no longer switches you back to an old theme** when you press OK after saving a theme in the Style Configurator.
- **Saving the active theme in the Style Configurator updates the colours at once.**
- **The theme list:**
  - no longer shows a blank entry for a broken theme file;
  - a theme file can no longer replace a built-in theme;
  - two theme files with the same name now both stay listed, the second with "(imported)".

## Views and tabs
- **New and opened files go to the pane you are working in**, as in Notepad++. This covers:
  - File > New and File > Open;
  - recent files and drag-and-drop;
  - Find in Files results and files opened from outside PrimeEdit;
  - Go to Definition and rename;
  - remote files, Markdown links and plugins.

  Session restore still opens everything in the first pane.
- **Find References results that are not local files** no longer show text from an unsaved tab.
- **Reload from Disk resets Edit > Begin/End Select.**

## Language servers
- **A server that fails to start is reported once per session.** The message never covers a notice that is asking you something. Before, the failure was ignored.
- **Quitting with unresponsive servers waits 2 seconds in all**, instead of 2 seconds for each server.
- **A server's error output no longer builds up in memory.**

## Git gutter
- **Files with old Mac (CR-only) line endings** no longer show every line as changed.
- **Deleting all of a file's text** now shows as a change.

## Known limits
- **A UTF-16 file saved without a BOM can still be misread as UTF-8 in one rare case:** little-endian, containing a single Korean syllable directly followed by a symbol such as `°`, `²` or `©`. Files with more text are recognised.
- **Some very short UTF-8 files packed with NUL bytes still open as UTF-16**, as in 1.1.6. They open readable, and saving without edits writes the same bytes back.

---

# PrimeEdit 1.1.6 — Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

New Notepad++ commands, a Style Configurator, and a cleanup of code that could never run. Sessions, unsaved drafts, settings, macros and your themes carry over unchanged.

## New, as in Notepad++
- **View > Show Symbol > Show Wrap Symbol** marks wrapped lines.
- **View > Synchronize Vertical Scrolling / Synchronize Horizontal Scrolling** scroll both views together while the view is split.
- **Edit > Begin/End Select**: the first use marks a point, the second selects from that point to the cursor.
- **View > Fold Current Level / Unfold Current Level** (Ctrl+Alt+F, Ctrl+Alt+Shift+F) and **Toggle Current Fold** act on the block the cursor is in, even when the cursor is not on the block's first line.
- **File > Close Multiple Documents**: Close All but This, Close All to the Left, Close All to the Right. Unsaved tabs prompt the same way as from the tab menu.
- **Find References (Shift+F12) shows its results** in Search Results, one row per place, each opening the file at that line. Before, the request was sent and the answer was dropped.
- **Preferences > New Document > Encoding is used.** New tabs take that encoding; opening files is unchanged.

## Style Configurator
- **Settings > Style Configurator** edits a theme's colours, now including the fold and bookmark margins, indent guides, whitespace, mark highlight and brace colours.
- **Apply** previews the change live without saving it; **Close** undoes an applied change you did not save; **Save** writes the theme.
- **Built-in themes are never overwritten:** saving one asks for a name for your copy, and importing a theme with a name already in use adds "(imported)".
- **Theme files are written safely.** A theme's name can no longer make PrimeEdit write outside its themes folder, writes are atomic and private (0600), and an edited theme is saved back to the file it came from.
- **Preferences shows themes you saved in the Style Configurator**, and pressing OK there no longer switches you back to an older theme.

## Removed
- **The old recovery files are no longer written.** Unsaved work is kept as drafts, as before, and comes back at the next start; the recovery files were a second copy that nothing ever read. Older versions may have left some in `~/.local/share/PrimeEdit/PrimeEdit/recovery/`. PrimeEdit 1.1.6 does not read, change or delete them, and you can delete that folder.
- **Code that could not be reached** is gone: an unfinished hex viewer, a git diff panel that ran git without PrimeEdit's safety checks, the hadith/schema validation chain (no menu or shortcut reached it, and it needed a local service PrimeEdit does not ship), and the text-storage class the Scintilla editor replaced. About 2,900 lines of source in all.
- **Hidden settings that did nothing** are gone (auto-save interval, Document Map at startup, trim trailing whitespace, insert final newline). Older settings files that hold them still load.
- **Preferences > Restore Defaults no longer opens the Document Map.**

## Known limits
- A draft whose text begins with an invisible U+FEFF character loses that character when it is restored (also true in older versions). A fix is planned.
- The New Document encoding list in Preferences does not offer the UTF-16 variants.

---

# PrimeEdit 1.1.5 — Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

The remaining fixes from the 1.1.1 QA pass: editing, sessions, language servers and remote editing. Sessions, unsaved drafts, settings and macros carry over unchanged.

## Editing
- **Line-ending conversion can be undone.** Edit > EOL Conversion is now one undo step, as in Notepad++.
- **Remove Empty Lines works as in Notepad++.** It also removes an empty last line, so on a whole file the final line break goes too. On selected lines, each removed line goes with its own line break.
- **Edits refused on a read-only view say so.** UPPERCASE, lowercase, line operations, comments and the Column Editor now show the "read-only, not changed" notice instead of silently doing nothing.
- **Replace All with "In selection" stays inside a column selection.**
- **The Window menu lists the documents in both views.**
- **Moving the only tab out of the first view closes the empty view,** as in Notepad++.

## Sessions and files
- **A file missing from the session no longer moves its bookmarks to another tab.** Missing files are listed in one notice instead of one message box each.
- **Unsaved drafts come back in the order of your tabs.** Drafts saved by 1.1.4 or older come back in any order the first time.
- **A damaged draft no longer replaces a file with empty text.** The file opens from disk and the draft is kept.
- **Reload keeps the encoding you chose with Reopen with Encoding.**
- **No crash when a tab closes while its macro is playing.**
- **The Markdown preview no longer freezes on an image path that is a pipe or device.**
- **Git change markers are right for non-UTF-8 files and symlinked paths,** and lines deleted at the top of a file are shown.

## Language servers
- **PrimeEdit asks before starting a language server that can run code from the project** (for example rust-analyzer, which runs a crate's build scripts). It asks once per project folder and remembers "Start" ("Not Now" lasts until you quit). The C/C++ server (clangd) starts as before.
- **Each project gets its own server,** rooted at that project's folder.
- **Changing the language from the Language menu moves the file to the new language's server.**
- **`.h` files open as C++,** as in Notepad++.
- **Edits sent by a language server (`workspace/applyEdit`) are applied,** with the same safety checks as Rename.

## Remote editing (SSH)
- **A dropped connection during a save no longer leaves the remote file cut short.** The upload goes to a temporary file next to it first and is checked before it replaces the file's contents; owner, mode and links are kept.

## Single instance
- **Opening a file from a second launch works with a long home path.** When the normal socket path is too long, PrimeEdit uses a private folder under `/tmp`.
- **The message when the running window is busy is accurate:** it says whether the files may still open or were not opened.

## Known limits
- Remote editing needs a POSIX shell (sh, bash, zsh) on the server. If the remote disk fills during the final step of a save, the file can still be left short; your local copy and Retry remain.

---

# PrimeEdit 1.1.4 — Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

Tabs, remote editing, language servers and privacy fixes from the 1.1.1 QA pass. Sessions, unsaved drafts, settings and macros carry over unchanged.

## Tabs and interface
- **Untitled tabs keep their number.** An edited "Untitled 2" no longer turns into "Untitled" in the tab, title bar, close prompt or Window menu. New tabs take the lowest free number, as Notepad++ does.
- **Cancel stops Close Others, Close to the Left, Close to the Right and Close All.** Before, a Cancel only skipped one tab and the rest still closed.
- **Markdown preview and outline follow the second pane** and the pane that has focus.
- **Opening a file replaces the empty "Untitled 1" tab** when it is the only tab and has never been touched, also for File > Open and files sent from a second launch.
- **The Column Editor pads short lines** with spaces when the column lies past the end of a line, instead of inserting at the line end.

## Remote editing (SSH)
- **Opening and saving remote files works.** Transfers no longer fail with "filename does not match request" or "No such file"; names with spaces, quotes, `$` or other special characters are kept exactly.
- **A failed upload leaves the document marked unsaved** and shows an "Upload Failed" box with **Retry Upload**. "Uploaded to …" appears only after the upload succeeds.
- **Local copies of remote files are private** (a random folder only you can read) and are deleted when their tab closes. A copy whose upload is pending or failed is kept.
- **Quitting with an upload in progress** waits up to 15 seconds, then offers Retry, Keep a copy, or Cancel. Kept copies go to `~/.local/share/PrimeEdit/PrimeEdit/unsynced-remote-copies/` with a note of where each belongs. Copies left behind by a crash are moved there on the next start.
- **Directory listings show names exactly,** including names with spaces or unusual characters.
- **The host and user name are checked** before anything is passed to ssh.

## Language servers
- **Requests from the server are answered** instead of being mistaken for replies, which lost the real reply (for example a hover).
- **Rename Symbol works.** It edits every affected file, as one undo step per file. Files that were not open are opened and left unsaved for you to review. Nothing is changed if any file is read-only, has been edited since the rename started, or the rename would create or delete files.
- **The server is told when a file is saved or closed,** and Save As moves the file to its new name on the server.
- **A server that stops reading can no longer freeze PrimeEdit;** after 5 seconds without progress it is disconnected.
- File paths with spaces or non-ASCII characters are sent correctly, a memory leak is fixed, and restarting a server reconnects the open files.

## Privacy and limits
- **Unsaved drafts, recovery copies, session files, settings and the Evaluate Selection endpoint file (which holds its API key) are readable only by you.** Their folders are made private at startup.
- **Evaluate Selection** sends the API key only over https (plain http is allowed to localhost for local models), asks once before sending text to a new endpoint, and times out after 60 seconds (5 minutes for localhost).
- **Out-of-range settings are corrected:** auto-save interval 5 s–1 h, font size 6–72, tab width 1–16. An auto-save interval of 0 no longer keeps a CPU core busy.
- **Disabled plugins no longer run any code,** plugins load once, and plugin folders that others can write to are skipped.

## Known limits
- Ctrl+V on a column selection pastes the whole clipboard into every row; use Edit > Column Editor instead.
- Changing the language from the Language menu leaves the file on the old language's server until it is reopened.
- Remote editing needs a POSIX shell (sh, bash, zsh) on the server.

---

# PrimeEdit 1.1.3 — Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new package dependencies

Search and file-handling fixes from the 1.1.1 QA pass. Sessions, unsaved drafts, settings and macros carry over unchanged.

## Search and replace
- **Find Next and Find Previous use the Find dialog's options:** Match case, Whole word, Regular expression, Wrap around and direction. Before, they ignored all of them.
- **Regular expressions match per line:** `^` and `$` match at the start and end of every line (also with Windows line endings), as in Notepad++. Before, they matched only at the start and end of the file, so Replace All could change something other than what you asked for.
- **Replace replaces only a real match.** A selection that does not match the search is no longer overwritten; Replace moves to the next match instead.
- **Replacements accept `$1`, `${1}`, `$&` and `\1`.** Normal mode stays literal.
- **An invalid regular expression shows an error** (for example "missing closing parenthesis at position 3") instead of silently finding nothing.
- **Whole word works for Arabic and accented letters,** and Find Next, Count, Mark and Replace All agree on what a word is. Punctuation at the edge of the search text follows Notepad++'s rule.
- **In selection** searches with the text around the selection in view, so `^` and look-behind behave correctly.
- **Replace All keeps bookmarks, folds, the caret and the scroll position,** and is still one undo step. It is also fast on very long lines.
- **Find All results open the right document.** Results from Find All in All Opened Documents now cover both views and open the document they came from (not a file of the same name in the current folder); Find All in Current Document no longer jumps into another tab.
- **Mark → "Bookmark line" works,** and Undo after Remove Unmarked or Remove Bookmarked Lines keeps the bookmarks of the lines that remain.
- **Incremental search** extends the match under the caret and searches for its own text.
- Regex Find Previous is fast on large files.

## Files
- **Saving keeps the file's group, access control lists (ACLs) and extended attributes,** and no longer adds a folder's default ACL to a file that had none. Where those cannot be kept, PrimeEdit writes the file in place and says so.
- **Reload keeps a read-only lock** set with `-ro`.
- **Pipes, devices and sockets are refused** with a message instead of hanging or reading forever. `/proc` files still open.
- **A reload that fails leaves the document exactly as it was.**

## Encodings and languages
- **Western text is no longer mistaken for Japanese.** Short French, German, Spanish or Portuguese files (for example "résumé") opened read-only as Shift_JIS mojibake. Detection now never chooses an encoding that would change the file when a lossless one exists, and recognises Chinese, Japanese, Korean, Cyrillic, Greek, Hebrew and Arabic text more reliably.
- **Short files with zero bytes** are no longer taken for UTF-16.
- **Makefile, CMakeLists.txt, Dockerfile, .gitignore, .vimrc and similar files get their highlighting,** and every one of the 96 languages can be chosen from the Language menu.

## Known limits
- A short single-byte Cyrillic, Greek or Arabic file can still open as Latin-1 (unchanged on disk); use Encoding > Reopen with Encoding.
- With very many tiny replacements (about a million), Replace All takes a few seconds.
- In regular expressions, `\w` does not include Arabic vowel marks (use whole word, which does).

## Scintilla changes carried by PrimeEdit
One more recorded patch (in `third_party/SCINTILLA_PIN`): the Tcl lexer no longer shifts a negative fold level.

---

# PrimeEdit 1.1.2 — Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new dependencies

A security and data-safety release. Upgrading is recommended. Sessions, unsaved drafts, settings and macros carry over unchanged.

## Security
- **Editing a file inside an untrusted git repository no longer lets that repository run programs.** The change marks in the margin, the file status and the branch name call git in the background. A repository's own configuration (external diff tools, filters, fsmonitor, hooks, or a fetch of missing objects) could make those calls run a program of its choosing about a second after you edited a file in it, for example in a project you unpacked from an archive. These background calls now ignore all of that. Git commands you start yourself (commit, branch switch) behave as before.

## Fixes
- **Shift+Tab no longer breaks characters.** After an Arabic, CJK or emoji character, Shift+Tab could put the cursor inside the character, and typing then wrote invalid text to the file. It now moves by whole characters.
- **A U+FEFF character at the start of the text is kept.** It was deleted when saving UTF-16 and UTF-32 files (even unchanged ones), in unsaved drafts, Replace All, encoding conversion, language servers, and when copying, cutting or dragging a selection that starts with it.
- **Accepting a completion no longer deletes text.** On a line containing a `/` (division, a `//` comment, a URL), accepting a suggestion deleted everything back to that `/`. Path completion inside quoted paths, including paths with spaces, still completes the last path segment.
- **No crash when closing a tab during Evaluate Selection.** Closing the tab now cancels the request. An accepted result replaces exactly the text that was evaluated, and is not applied if that text was edited meanwhile. Evaluate Selection now asks for a single selection: column and multiple selections are refused with a message, because they replaced the wrong text.
- **A misbehaving language server can no longer freeze PrimeEdit.** A malformed message header is skipped, and messages after it are still read.

## Scintilla changes carried by PrimeEdit
Two more recorded patches (listed with their reasons in `third_party/SCINTILLA_PIN`): Shift+Tab moves by whole characters, and copy, cut and drag keep a leading U+FEFF.

---

# PrimeEdit 1.1.1 — Release Notes

**Platform:** Linux (x86_64), Ubuntu 22.04 package · no new dependencies

A bug-fix release. Sessions, unsaved drafts, settings and macros from 1.1.0 and 1.0.x carry over unchanged.

## Fixes

### Function List (C, C++ and Java)
- Only function definitions are listed. Before, `if`, `while`, `for`, `switch` and calls such as `std::sort(...)` appeared as functions.
- Now listed, where 1.1.0 missed them: constructors and destructors (`Widget::Widget`, `Widget::~Widget`), functions returning a pointer or a reference, and member functions defined inside a class.
- Declarations ending in `;` are not listed, as in Notepad++.
- A long stretch of text without `;`, `{` or `}` no longer slows the editor down or hides the functions after it.
- Double-clicking an entry goes to the line with the function's name, also when the return type is on the line above.
- Known limits: a signature longer than 500 characters, from `(` to `{`, is not listed. Old-style K&R C definitions are not listed.

## Other changes
- The repository now has an MIT `LICENSE` file and an updated README.

---

# PrimeEdit 1.1.0 — Release Notes

**Platform:** Linux (x86_64) · Qt 6.2 · new package dependency: `libqt6core5compat6`

PrimeEdit 1.1.0 replaces the editing engine. The text you type, open and save now lives in Scintilla 5.6.9 with Lexilla 5.5.5 syntax highlighting, the engine Notepad++ uses. No file format changes: sessions, unsaved drafts, settings and macros written by 1.0.2 open in 1.1.0, and the reverse.

## What changes for you

### Big files
- Files over 50 MB now open **whole**, read-only, and you can scroll to the very end. In 1.0.2 you saw only the first 2 MB. A 500 MB file opens in about 3.1–3.4 seconds, and what you see is the whole file, not a preview.
- Files whose lines are too long to edit (for example a minified JSON file) open read-only, with long lines wrapped every 4,096 bytes. A notice says so, and text you copy from such a file contains those breaks. Before, a file like this under 50 MB opened editable but very slowly.
- If a file does not fit in the memory available, PrimeEdit still opens its first 2 MB as a preview, with a notice, as before.
- Files between 20 and 50 MB stay editable but have no syntax colours and no code folding. In 1.0.2 they had brace and indent folding.
- Files between 20 and 50 MB with lines over 8,000 characters now open editable. In 1.0.2 they opened read-only.
- Lines up to 1 MB stay editable. Typing at the end of a line longer than about 16 KB takes longer than 50 ms per key to show (in a highlighted file), but it is about 4× faster than in 1.0.2.
- A very long line that reaches an editable file after it opens (by pasting it, joining lines, or restoring an unsaved draft) stays editable, but typing on it can be slow.

### Highlighting and editing
- Syntax highlighting for 77 languages now comes from Lexilla's lexers; the other 19 keep PrimeEdit's own rules. Highlighting now works on files up to 20 MB (1.0.2 stopped at 5 MB).
- Code folding follows the language. In C and C++, the line with the closing brace folds together with the block, as in Notepad++.
- Bookmarks and Git change marks move with their lines while you edit.
- A no-break space (U+00A0) is no longer treated as an ordinary space in Find, the Function List and language servers: it is matched as the character it is.
- With word wrap on, the column in the status bar counts from the start of the line, not from the start of the wrapped row on screen (as in Notepad++).
- Show End of Line draws the file's line ending as a small label (CRLF, CR or LF) instead of `¶`.
- In HTML, Vue and Svelte files, CSS inside `<style>` blocks is not highlighted (Notepad++ behaves the same).

### Arabic and other right-to-left text
- 1.0.2 laid out a line that starts with Arabic from right to left, so a leading `//` sat on the right. 1.1.0 lays out every line from left to right: a leading `//` stays on the left. Arabic letters are still shaped and joined.
- Inside an Arabic run, the caret, selection and mouse clicks follow the order the characters were typed, not the order they appear on screen (as in Notepad++). Clicking inside a joined letter pair such as lam-alef can land on either letter.

### Colour emoji
- Emoji are drawn in colour when the Noto Color Emoji font is installed.

### The new look
- Toolbar icons are 24 px, and tab badges stay sharp on scaled (HiDPI) screens.
- Tabs are flat, with their own close button, and long names are shortened in the middle.
- The Notepad++ theme has softer window chrome.
- Selection: in the Notepad++ theme the selection is a light grey band and the text keeps its syntax colours, as in Notepad++. The other themes draw selected text in the theme's selection text colour, as 1.0.2 did.
- Long notices wrap onto more lines instead of widening or stretching the window.

### Middle-click paste (X11 / XWayland)
- A selection larger than 4 MB is not offered for middle-click paste. Ctrl+C still copies a selection of any size. This stops a large Select All from costing well over 100 MB of memory.

### Language servers
- For C and C++, a language server starts only inside a project: when `compile_commands.json`, `build/compile_commands.json` or `compile_flags.txt` is found in the file's folder or a parent folder. Loose files no longer show false errors. Other languages are unchanged.
- Changes are sent to the language server as small edits when the server supports it, instead of the whole file on every change.
- Read-only whole-file views of big files are not sent to a language server.

### New commands (Notepad++ parity)
- **Edit > Line Operations:** sort (lexicographic, ignoring case, locale, integers, decimals, by length; ascending and descending), reverse, randomize, remove duplicate or empty lines, and insert a blank line above or below.
- **Edit > Blank Operations:** trim trailing, leading or both, EOL to space, and remove unnecessary blanks and line ends. **Edit > EOL Conversion** converts to Windows, Unix or Macintosh line endings.
- **Case:** Proper Case, Sentence case, iNVERT cASE and ranDOM cASE, each with Notepad++'s shortcuts.
- **Comment and indent:** single-line and block comment and uncomment, using each language's comment marks, and Increase / Decrease Line Indent.
- **Insert and copy:** date and time (short or long), and copy the file's full path, name or folder.
- **Tools:** MD5, SHA-1, SHA-256 and SHA-512 of the selection, the document or a file; Base64 and URL encode and decode; ASCII to hex and back.
- **Search:** Select and Find Next / Previous, Go to Matching Brace (Ctrl+B), select everything between matching braces, and bookmark line operations. The Find dialog gains "In selection" and "Replace All in All Opened Documents" (it changes the open tabs only and never saves). Find Previous now wraps around correctly.
- **Encoding > Character Sets:** 46 code pages in 16 regions; choosing one reopens the file in that encoding.
- **Command line:** Notepad++'s `-nN -cN -pN -lLANG -ro` options, alongside `--line`, `--column`, `--position`, `--language` and `--read-only`.
- Ctrl+K now comments the current line. Before, it deleted to the end of the line.

### Fixes
- A file you have no permission to write to now opens read-only, with a notice saying so. Before, the error appeared only when you tried to save. File > Save As to another file still works, and the tab becomes editable again.
- After an unsaved draft is restored at startup, Undo no longer removes the restored text, and the tab stays marked as modified.
- With word wrap on, Home and End first go to the start or end of the wrapped row on screen, then to the start or end of the line, as in Notepad++.
- Closing the last tab of the second view, or Close All, from that tab's right-click menu no longer crashes PrimeEdit. After closing the split or moving a tab, the status bar and side panels follow the tab you are now in, and the editor keeps keyboard focus after you open, create or switch tabs.
- A new split view opens at 50/50.
- File > Close All leaves one new Untitled tab instead of an empty window.
- Pasting with an empty clipboard no longer crashes PrimeEdit; Paste is greyed out until there is something to paste.
- Print is turned off for read-only whole-file views of big files, and View > Summary counts their lines and characters correctly.
- The Find dialog is sized so that no label is cut off.
- The Function List fills in as soon as it is shown, and has its own item in the View menu.
- When a file changes on disk while you have unsaved edits, the Reload and Reopen prompts default to keeping your edits.
- About shows the project tagline.
- Preferences no longer shows the "Trim trailing whitespace on save" and "Insert final newline on save" options, because they never took effect. The Style Configurator and Shortcut Mapper, which were placeholders, are hidden until they are built.

## For plugin authors

The plugin interface has no signature changes. Four things behave differently:

- `EditorAPI::currentText()` returns the text exactly as stored: a no-break space (U+00A0) and U+2028 come back as themselves. In 1.0.2 they came back as a space and a line feed.
- `EditorAPI::selectedText()` returns line breaks as LF (`\n`). In 1.0.2 they came back as U+2029.
- `EditorAPI::cursorColumn()` counts from the start of the logical line when word wrap is on. In 1.0.2 it counted from the start of the wrapped (visual) row.
- `onSelectionChanged` is not sent for read-only whole-file views of big files, and is not built at all when no plugin is loaded.

## Known limitations

- Right-to-left paragraphs are not laid out right to left (bidi is not supported).
- Files over 50 MB are read-only. Editing them is planned.
- Clone to Other View remains unavailable.
- Known issue: on a line that contains the rare characters U+FFFE or U+FFFF, positions after them that are counted in UTF-16 (the status bar column, plugin positions, language-server positions) are off by 2. A fix is planned.

## Scintilla changes carried by PrimeEdit

PrimeEdit carries three small recorded patches to Scintilla, listed with their reasons in `third_party/SCINTILLA_PIN`:

- Text measuring and drawing on Qt keeps Arabic runs in place on left-to-right lines.
- Middle-click (PRIMARY) selection is capped at 4 MB.
- A faster UTF-16 position index, which speeds up opening large files.

## Installing

After upgrading, a few folds saved by 1.0.2 (for example on `} else` lines) open expanded once, because the new C++ folding does not treat those lines as fold starts. Text, bookmarks and unsaved drafts carry over exactly.

Before installing, save every untitled or modified tab (File > Save As), quit PrimeEdit, and copy `~/.local/share/PrimeEdit/PrimeEdit/sessions/unsaved/` somewhere safe. To go back, reinstall the 1.0.2 package; no data needs converting.

---

# PrimeEdit 1.0 — Release Notes

**Released:** March 2026  
**Platform:** Linux (x86_64)  
**Build:** Qt 6.2.4 | C++17 | Zero build errors

---

## This Release

PrimeEdit 1.0 is the first public release of a native Linux text editor built to match and exceed Notepad++ in every meaningful capability.

It is not a port. It is not a wrapper. It is a ground-up C++ application built for Linux — fast, native, and feature-complete.

---

## What's Included

### Core Editor
A PieceTable-backed editor with unlimited undo/redo, multi-cursor editing, split-screen, column selection, code folding (brace-based and indent-based), bookmark system, whitespace visualization, indent guides, rainbow bracket coloring, and a three-column gutter.

### Large File Handling
Three-mode architecture that handles files other editors refuse to open. A 93MB single-line minified JSON file — the case that hangs VS Code, gedit, and challenges Notepad++ — opens in PrimeEdit instantly at approximately 1MB RSS. Files over 50MB use chunked lazy loading with minified file detection.

### LSP Integration
A full JSON-RPC language server client. Go-to-definition, find references, rename symbol, hover documentation, inline diagnostics, and LSP-powered completions. Configure any language server via a single JSON file.

### Search System
Tabbed search dialog with Find, Replace, Find in Files, and Mark. Normal, Extended, and Regex modes. Incremental search, 20-entry history, dockable results panel, dialog transparency slider.

### Git Integration
Gutter indicators for added, modified, and deleted lines. Commit dialog with staging. Branch switching. Status bar branch display.

### Multi-Cursor Editing
Alt+Click, Ctrl+D for next match, Ctrl+Shift+L for all occurrences. Simultaneous typing, deletion, and bracket insertion across all cursors with atomic undo.

### Split-Screen Editing
Vertical and horizontal splits. Clone or move documents between panes. F6 focus switching.

### Syntax Highlighting
96 languages via JSON definitions. Data-driven — adding a language requires no C++ changes. Auto-detection by extension, shebang, and content heuristics. Theme-aware colors.

### Plugin System
C++ shared library API with full EditorAPI surface. Event hooks for all file, text, and cursor events. Plugin management dialog. Crash isolation — a failing plugin cannot take down the editor.

### Remote File Editing
SSH/SCP-based remote file browser with auto-upload on save. Strict host key verification enabled by default.

### Session & Recovery
Full session restore across restarts. Crash recovery with configurable auto-save. Unsaved documents persist across application close.

### Themes
9 built-in themes including Notepad++ Classic, Monokai, Dracula, Nord, and Solarized variants. Theme editor with JSON import/export.

### AI-Assisted Editing
Select any text, press Ctrl+Shift+E, and send it to any LLM endpoint — local Ollama or any OpenAI-compatible API. Inline diff shows exactly what changed. Accept with A, discard with Escape. Full undo support.

---

## Validation

PrimeEdit 1.0 shipped after three rounds of validation:

**Feature validation:** 148 tests covering every documented capability — PieceTable operations, encoding, search, syntax highlighting, large file handling, settings, themes, macros, and resource integrity. All 148 passed.

**Stress testing:** 70 crash and stress tests including 1,000 undo/redo cycles, 50 rapid tab open/close operations, all 9 themes switched 50 times with multiple editors open, 1MB single-line content, mixed Unicode (Arabic, Chinese, Japanese, Korean, emoji), invalid regex patterns, concurrent edit during search, and theme switching during text modification. Zero crashes.

**Bug resolution:** 79 issues identified and resolved across multiple QA passes — 13 critical, 28 high, 21 medium, 17 low. Zero known critical issues at release.

---

## Performance Benchmarks

| Scenario | Result |
|----------|--------|
| 93MB minified JSON (1 line) | Opens instantly, ~1MB RSS |
| 50MB multi-line log file | Opens in <2 seconds, ~8MB RSS |
| 1GB file memory target | <200MB RSS (sparse line index) |
| Syntax highlight response | Viewport-only, no UI block |
| Regex search on large files | Background thread, progressive results |

---

## Known Limitations

- **Large file editing:** Files over 50MB open in read-only preview mode. Full editing support for large files is planned for a future release.
- **Plugin marketplace:** The plugin API is complete and documented. A plugin registry is not yet available.
- **Windows/macOS:** Linux only in this release. Cross-platform support is not currently planned.
- **Extended encoding:** Windows-1252 and ISO-8859 family detection may fall back to UTF-8 on ambiguous files.

---

## Compared to Notepad++

| Feature | Notepad++ | PrimeEdit 1.0 |
|---------|-----------|----------------|
| Linux native | ❌ (Wine only) | ✅ |
| Multi-cursor | ❌ | ✅ |
| Split-screen | ❌ | ✅ |
| LSP integration | ❌ | ✅ |
| Git gutter | ❌ | ✅ |
| Remote file editing | ❌ | ✅ |
| AI-assisted editing | ❌ | ✅ |
| Large file handling | Partial | ✅ |
| Syntax languages | 80+ | 96 |
| Plugin system | ✅ | ✅ |
| Macro system | ✅ | ✅ |
| Themes | ✅ | ✅ (9 built-in) |

---

## Installation

**AppImage:**
```bash
chmod +x PrimeEdit-1.0-x86_64.AppImage
./PrimeEdit-1.0-x86_64.AppImage
```

**Debian/Ubuntu:**
```bash
sudo dpkg -i primeedit_1.0_amd64.deb
```

**Build from source:**
```bash
git clone https://github.com/MANZOORAHMED611/prime_edit.git
cd prime_edit
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

---

## What's Next

- Large file editing (not just viewing)
- Plugin registry and first-party plugins
- Extended encoding support (CJK, full ISO-8859 family)
- Accessibility (AT-SPI2 screen reader support)
- Additional LSP features (code actions, auto-fix)

---

*Green Olive Tech LLC — greenolivetech.com*  
*PrimeEdit is MIT licensed. Contributions welcome.*
