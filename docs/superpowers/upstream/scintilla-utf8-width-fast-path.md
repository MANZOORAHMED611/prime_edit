# DRAFT upstream report — not filed. Filing needs the owner's approval.

Target: Scintilla feature requests or bug tracker
(https://sourceforge.net/p/scintilla/feature-requests/) or the scintilla-interest
list. Component: core (src/CellBuffer.cxx).

Upstream status: not yet reported (draft: this file; filing needs the owner).

---

## Title

CellBuffer: ASCII fast path in CountCharacterWidthsUTF8 makes the UTF-16
line-character index about 14 times faster on ASCII text

## Versions

Scintilla 5.6.9 (scintilla569.tgz). `CountCharacterWidthsUTF8` is unchanged in
the current release.

## Symptom

An application that calls `SCI_ALLOCATELINECHARACTERINDEX(SC_LINECHARACTERINDEX_UTF16)`
(for example to map positions for a language server or a UTF-16 widget toolkit)
pays for `CellBuffer::RecalculateIndexLineStarts` once per load. For each line it
copies the text and counts its characters with `CountCharacterWidthsUTF8`. On a
large ASCII file this is a visible part of the open (figures below).

## Cause

`CountCharacterWidthsUTF8` (anonymous namespace in `CellBuffer.cxx`) classifies
every character through `UTF8Classify`, one call per byte for ASCII text.

## Proposed fix

While at least 8 bytes remain and none of the next 8 has the high bit set, add 8
to `countBasePlane` and advance 8 bytes; otherwise take the existing
per-character step.

```cpp
	while (remaining > 0) {
		// ASCII fast path: 8 bytes with the high bit clear are 8 one-byte
		// characters, each counted in the base plane.
		if (remaining >= 8) {
			std::uint64_t block;
			std::memcpy(&block, sv.data(), sizeof(block));
			if ((block & 0x8080808080808080ULL) == 0) {
				cw.countBasePlane += 8;
				sv.remove_prefix(8);
				remaining -= 8;
				continue;
			}
		}
		const int utf8Status = UTF8Classify(sv);
```

`<cstring>` and `<cstdint>` are already included. The `memcpy` reads 8 bytes
only when 8 remain, and it is alignment-safe.

## Why the result is identical

For a byte below 0x80, `UTF8Classify` returns width 1, and `CountChar(1)` adds 1
to `countBasePlane`. The fast path runs only at a position the per-character loop
also reaches, and only when the next 8 bytes are each below 0x80, where that loop
would take 8 one-byte steps each adding 1 to `countBasePlane`. Every other step
is unchanged, so by induction the returned `CountWidths` (`countBasePlane`,
`countOtherPlanes`) is identical for every input.

Tested by compiling the original and the patched function side by side and
comparing both fields on 3,000,460 inputs: 10^6 random strings of length 0–64
from each of three generators (uniform bytes; 95 % ASCII with valid 2-, 3- and
4-byte characters and lone high bytes; valid UTF-8 only), plus edge cases (lengths
around multiples of 8, one high byte at every offset of an 8-byte block,
multi-byte characters straddling 8-byte boundaries, truncated and invalid tails).
No difference; the fast path ran 2,604,761 times on the ASCII-heavy set. The same
comparison under AddressSanitizer and UndefinedBehaviorSanitizer reported nothing.

## Measured

Function alone, 256 MiB of ASCII in 64-byte lines, g++ 11.4 `-O2`, x86-64, three
rounds: 2.46–2.55 ns per byte before, 0.17–0.18 ns per byte after.

In a Qt application that loads a document through `ILoader` and then allocates
the UTF-16 index, time from launch to the last paint of the editor view, offscreen
platform, three runs each, the two builds interleaved, on an 80-core machine
already under a load of about 9:

| File | Without the patch | With the patch |
|---|---|---|
| 500 MB, ASCII, 80-byte lines (6,250,001 lines) | 4.20, 4.77, 4.33 s | 3.22, 2.98, 3.11 s |
| 97 MB JSON (23,708 lines) | 1.76, 1.77, 1.76 s | 1.53, 1.59, 1.52 s |

The total UTF-16 length and every line's index start were identical with and
without the patch on 342 files (ASCII, Arabic, emoji, invalid UTF-8, mixed line
ends, random byte mixes, and the two files above).

PATCH: third_party/patches/0003-utf8-width-ascii-fast-path.patch (in the PrimeEdit
repository; paste its body here when filing)
