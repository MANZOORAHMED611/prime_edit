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

