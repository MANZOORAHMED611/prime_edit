# DRAFT upstream report — not filed. Filing needs Mohammed's approval.

Target: Scintilla bug tracker (https://sourceforge.net/p/scintilla/bugs/) or the
scintilla-interest list. Component: Qt platform layer (qt/ScintillaEditBase/PlatQt.cpp).

---

## Title

Qt: a style run whose first strong character is Arabic or Hebrew is measured as
zero or short width and never drawn

## Versions

Scintilla 5.6.9 (scintilla569.tgz), Qt 6.2.4 (Ubuntu 22.04), Linux/X11 and offscreen.
The same `MeasureWidths` / `MeasureWidthsUTF8` code is in the current release.

## Symptom

In a Qt build, a line such as `مرحبا بالعالم` (plain text, no lexer) or the comment
of `// تعليق بالعربية` in a C++ document paints nothing. The caret after End sits
at the start of the line, and clicking inside the text hits the wrong positions.

## Cause

1. `SurfaceImpl::MeasureWidths` and `MeasureWidthsUTF8` lay the run out in one
   `QTextLayout` with the default text direction (`Qt::LayoutDirectionAuto`).
   A run whose first strong character is right-to-left becomes a right-to-left
   paragraph, so `QTextLine::cursorToX(i)` returns *visual* positions: they
   decrease with `i`, and the end of the run maps to its left edge (x = 0).
   Scintilla receives a run of width 0 (or short), and `EditView.cxx` skips
   drawing a run whose width is not positive.
2. Forcing `QTextOption::setTextDirection(Qt::LeftToRight)` on the layout is not
   enough. For a run that contains a left-to-right item followed by a
   right-to-left item (`// تعليق`), `cursorToX` at the item boundary returns the
   neighbouring item's edge (Qt prefers the item with the paragraph direction,
   qtextlayout.cpp `QTextLine::cursorToX`), so positions are still not
   monotonic and `LineLayout::FindBefore` (binary search) misbehaves.
3. The `DrawText*` functions paint through `QPainter::drawText`, whose default
   layout direction is Auto as well, so an Arabic-led run is painted as a
   right-to-left paragraph: `//` in `// مرحبا` is drawn at the right, not where
   `MeasureWidths` (once fixed) puts it.

## Minimal reproduction

Standalone Qt program (no Scintilla needed) showing cause 1:

```cpp
#include <QGuiApplication>
#include <QTextLayout>
#include <QImage>
#include <cstdio>
int main(int c, char **v) {
    QGuiApplication a(c, v);
    QImage img(10, 10, QImage::Format_ARGB32);
    QFont f("DejaVu Sans Mono"); f.setPointSize(10);
    QString s = QString::fromUtf8("مرحبا بالعالم");
    QTextLayout tl(s, f, &img);          // as in PlatQt.cpp MeasureWidths
    tl.beginLayout(); QTextLine l = tl.createLine(); tl.endLayout();
    for (int i = 1; i <= s.size(); ++i) printf(" %.0f", l.cursorToX(i));
    printf("\n");                         // prints 94 86 78 ... 8 0: last position 0
}
```

In Scintilla (any Qt example app): `SCI_SETTEXT` with `مرحبا بالعالم\n`, then
`SCI_POINTXFROMPOSITION(0, SCI_GETLINEENDPOSITION(0))` returns the line's start
x, and nothing is painted on line 1.

Measured with the patched and unpatched `SurfaceImpl` (DejaVu Sans Mono 10 pt,
UTF-8), last position vs `WidthTextUTF8`:

| text | unpatched last | patched last | WidthText |
|---|---|---|---|
| `// تعليق بالعربية ✓` | 0.00 | 148.44 | 148.44 |
| `مرحبا بالعالم` | 0.00 | 101.56 | 101.56 |
| `int total = add_numbers(2, 3); // نداء` | 265.62 | 296.88 | 296.88 |
| `🎉 مرحبا` | 0.00 | 54.69 | 54.69 |

## Proposed fix

Patch against 5.6.9 `qt/ScintillaEditBase/PlatQt.cpp` (the file PrimeEdit
carries as `third_party/patches/0001-qt-ltr-text.patch`; paste its body here):

- `MeasureWidths` / `MeasureWidthsUTF8`: split the run into pieces whose strong
  characters share one direction (digits go with left-to-right), lay each
  piece out with its own explicit text direction (where `cursorToX` is
  monotonic), and accumulate per-character advances in logical order. A piece
  that still mixes directions through explicit override/embedding controls is
  scaled to its `horizontalAdvance`. Result: positions never decrease, all
  bytes of a character share one position, and the last position equals
  `WidthText` / `WidthTextUTF8`.
- `DrawTextNoClip`, `DrawTextTransparent`, `DrawTextNoClipUTF8`,
  `DrawTextTransparentUTF8`: `GetPainter()->setLayoutDirection(Qt::LeftToRight)`
  before `drawText`, so a run is painted from `rc.left` in the order measured.
  Inside a run, Qt's bidi algorithm still orders Arabic right to left.

Behaviour change to note: inside a right-to-left run, caret positions follow
logical order (Scintilla on Qt has no bidirectional mode: `SetBidirectional` is
a no-op there).

PATCH: third_party/patches/0001-qt-ltr-text.patch (in the PrimeEdit repository)
(branch sc6/patch, commit c138f84)
