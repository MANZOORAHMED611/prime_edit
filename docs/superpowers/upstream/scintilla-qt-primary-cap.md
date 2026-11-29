# DRAFT upstream report — not filed. Filing needs the owner's approval.

Target: Scintilla bug tracker (https://sourceforge.net/p/scintilla/bugs/) or the
scintilla-interest list. Component: Qt platform layer
(qt/ScintillaEditBase/ScintillaQt.cpp).

---

## Title

Qt/X11: every selection change copies the whole selection into the PRIMARY
selection, which is slow and retains memory for large selections

## Versions

Scintilla 5.6.9 (scintilla569.tgz), Qt 6.2.4 (Ubuntu 22.04), Linux, xcb platform
(X11 and XWayland). `ScintillaQt::ClaimSelection` is unchanged in the current
release.

## Symptom

On a platform where `QClipboard::supportsSelection()` is true:

- Select All on a 60 MiB read-only document raised the process's resident memory
  by about 120 MiB (measured +122,884 kB, three runs; another run measured
  +174,872 KiB), and it stays raised while the selection exists.
- With a selection of about 16 MiB, each Shift+Arrow that changes the selection
  took 72–103 ms from key press to paint, against about 9 ms when nothing is
  copied. At 8 MiB the first such copy (into cold memory) still took 43–73 ms;
  later ones took about 21–34 ms (median).

## Cause

`ScintillaQt::ClaimSelection` runs on every selection change. For any non-empty
selection it calls `CopySelectionRange` (a full copy of the selected text) and
`CopyToModeClipboard(st, QClipboard::Selection)`, which builds a `QMimeData`
with the text converted to UTF-16. Nothing limits the size, so the cost grows
with the selection on every caret move that extends it.

A lazily filled `QMimeData` would not help much: clipboard managers that watch
PRIMARY (Klipper, GPaste, CopyQ) request the data on every change.

## Reproduction

1. Build any Qt example that hosts `ScintillaEdit` and run it under xcb.
2. `SCI_SETTEXT` with 60 MB of text (for example 64-byte lines).
3. Note `VmRSS` in `/proc/<pid>/status`, send `SCI_SELECTALL`, and wait a
   few seconds: `VmRSS` has grown by about twice the document size.
4. `xclip -o -selection primary | wc -c` prints the full document length.

## Proposed fix

Cap the size offered as PRIMARY. Read the length from the selection ranges
(`Selection::Length()`, no copy). Above the cap, copy nothing and set
`primarySelection = false`. If this widget still owns PRIMARY
(`QClipboard::ownsSelection()`), release it with
`clear(QClipboard::Selection)`, so that an earlier, smaller selection is not
pasted in its place. Never clear a PRIMARY that another application owns. An
explicit Copy (CLIPBOARD) is unaffected. PrimeEdit uses 4 MiB. Upstream might
prefer a property instead (for example a new message to set the cap, where 0
means no limit).

Behaviour to note: with `primarySelection` false, the selection is drawn with
`SC_ELEMENT_SELECTION_SECONDARY_BACK`. That already happens today whenever
another application owns PRIMARY, so applications that set the selection colour
may want to set the secondary one as well.

PATCH: third_party/patches/0002-qt-primary-selection-cap.patch (in the PrimeEdit
repository; paste its body here when filing)
