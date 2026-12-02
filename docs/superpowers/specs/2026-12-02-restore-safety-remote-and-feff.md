# Restore safety: remote leftovers and a leading U+FEFF in drafts

**Status:** Draft, for Umar's spec gate
**Date:** 2026-12-02 · **Base:** `master` at `958edde` (1.1.6) · **tier: T2.** Both items change how stored user data is read or cleaned up at startup. Neither changes a file format, and neither deletes anything that 1.1.6 keeps.
**fixes_artifact:** prime-edit 1.1.6 (`prime-edit_1.1.6_amd64.deb`, tag `v1.1.6` on `958edde`); every behaviour below ships in it.
**Sources:**
- Second QA pass on 1.1.6, core slice, MAJOR 2 (repro `scratchpad/qa2/core/h/leftover.cpp`).
- Backlog, Phase 3: "A draft whose text starts with U+FEFF loses it on restore". The XFAIL test is `test_a2_leading_feff::draftKeepsLeadingFeff`.

## 1. Objective

**R1. Do not delete a remote copy that the restore has just opened.**
- **The bug today:**
  - `main.cpp` runs `restoreAndOpen` (drafts, then session files) first, and `MainWindow::recoverRemoteLeftovers()` after it.
  - Drafts and `session.json` record a remote file by its local copy's path, `/tmp/prime-edit-remote-XXXXXX/<n>/<name>`.
  - After a crash, the store directory has no live owner, so the sweep (`RemoteFileStore::recoverLeftovers`, `remotefilestore.cpp:229-246`) treats it as abandoned. A synced copy is then deleted with `removeRecursively` (:243). An unsynced copy is moved to `<AppData>/unsynced-remote-copies/` (:239).
  - Either way, the tab the restore just opened now points at a path that no longer exists. Save fails with "No such file or directory".
- **The fix:** the sweep runs before the restore. A restored entry whose copy the sweep removed or moved then goes down the path that already exists for a missing file:
  - a draft opens in a new untitled tab, with its text and the notice "%1 could not be opened. Its unsaved text was restored in a new tab." (`Session::placeDraft`, `session.cpp:448-475`);
  - a session entry without a draft is skipped, as for any missing file.
  - Unsynced copies are still moved to the kept folder and reported in the same notice as today.

**R2. Restore a draft whose text starts with U+FEFF with that character.**
- **The bug today:** Qt 6.2.4's `QJsonDocument::fromJson` drops a raw U+FEFF (UTF-8 `EF BB BF`) at the start of a JSON string. An escaped `﻿` survives. `toJson` writes the character raw.
- **The fix, in two parts:**
  - **Writing:** every draft entry is written with each raw `EF BB BF` in the serialized JSON replaced by the six ASCII bytes `﻿`.
  - **Reading:** before parsing a draft entry, a leading file BOM is removed, and every other raw `EF BB BF` is replaced with `﻿`.

  This also recovers drafts that 1.1.6 and older already wrote, because their raw bytes are still on disk.

**Measured targets:**
- **R1:** restored remote tabs whose file is missing after startup go from 1 per crashed remote tab to 0. Restored drafts of such tabs show their text in an untitled tab.
- **R2:** `draftKeepsLeadingFeff` goes from XFAIL to PASS.

## 2. Why this design

**R1.**
- **Running the sweep first is the smallest correct change.** The sweep already decides correctly what is abandoned. Only the order was wrong.
- **The alternative, not taken:** "skip directories holding a path the restore opened" would keep a dead session's directory alive for as long as the tab is open. That directory has no owner lock, so the next launch's sweep would delete it while this session uses it. The first restore would also re-open a tab whose remote link is already gone (backlog: "The remote-file mapping is lost after a session restore"), so Save would only write a local temp file the user cannot see.
- **The untitled tab is clearer:** it keeps the text and asks for Save As.

**R2.**
- **No format change.** `﻿` and a raw `EF BB BF` are the same JSON value (RFC 8259 §7), so every PrimeEdit version reads the new files the same way, and only the Qt bug behaved differently.
- **The replacement only touches strings.** In UTF-8, `EF BB BF` can only encode U+FEFF, and JSON whitespace outside strings is limited to space, tab, LF and CR. A raw `EF BB BF` in output that `toJson` produced can therefore only sit inside a string, so the replacement changes no structure.
- **Reading old files:** on input, the only other place the bytes can appear is a file BOM at offset 0, which Qt never writes, but an editor might. It is removed before the replacement, because `﻿` outside a string would be invalid JSON.

## 3. Scope

**In:**

| # | Change | Location |
|---|---|---|
| S1 | Split the leftover handling into two steps. **Sweep:** `RemoteFileStore::recoverLeftovers()`, unchanged, called from `main.cpp` after `MainWindow` is constructed and before `restoreAndOpen`. **Report:** `MainWindow::reportRemoteLeftovers(const RemoteFileStore::KeepResult &)`, called after `restoreAndOpen`, so the notice stays visible, as today. Remove `MainWindow::recoverRemoteLeftovers()`, or make it a thin wrapper that the tests use. | `src/main.cpp:153-157`, `src/ui/mainwindow_remote.cpp:338-345`, `mainwindow.h` |
| S2 | Add `QByteArray FileUtils::escapeRawFeff(QByteArray json)`, which replaces every `EF BB BF` with `﻿`, and `QByteArray FileUtils::prepareJsonForParse(QByteArray bytes)`, which removes a leading `EF BB BF` and then calls `escapeRawFeff`. | `src/utils/fileutils.{h,cpp}` |
| S3 | Draft writer: `writeFileAtomic(..., escapeRawFeff(QJsonDocument(obj).toJson()))`. | `session.cpp:553` |
| S4 | Draft reader: `fromJson(prepareJsonForParse(file.readAll()))`. | `session.cpp:384` |
| S5 | Remove the `QEXPECT_FAIL` from `draftKeepsLeadingFeff`. | `tests/regression/test_a2_leading_feff.cpp:224-227` |
| S6 | Strike the backlog entry (U+FEFF) and add a 1.1.7 release-notes line for both items. | docs |

**Out:**
- `session.json`, settings, themes, macros and named sessions. Their strings hold paths and names, where a leading U+FEFF does not occur in practice. They can use the same two helpers later.
- Keeping the remote link across a restore. That is the backlog item "remote-file mapping lost after restore", which needs a `session.json` change and its own spec.
- Any change to what the sweep treats as abandoned (`isAbandonedSessionDir`), or to what it keeps or deletes.

## 4. Contracts

- **C1.** The sweep never touches a store directory whose `.owner` is locked. The `MainWindow`'s own store is created lazily on the first remote open (`mainwindow_remote.cpp:37`), so it does not exist yet when the sweep runs; any store that does exist and is live holds its `.owner` lock from its constructor (`remotefilestore.cpp:143-148`). This is unchanged and is re-tested in T2.
- **C2.** The sweep deletes exactly what 1.1.6 deletes, and keeps exactly what 1.1.6 keeps. Only the time it runs changes.
- **C3.** Draft files stay valid JSON with the same keys and values, readable by 1.1.6.
- **C4.** A draft file that 1.1.6 would read as valid is read as valid, with an identical value except for leading U+FEFF characters, which come back. A file 1.1.6 would move to `corrupt/` is still moved there.
- **C5.** Single-instance order is unchanged: lock, socket, cache recovery, settings, then the window.

## 5. Test strategy

Test-first. Each test fails on `958edde`, except T2, T4 and T6, which guard behaviour that must not change. New suite: `test_restore_safety`, registered in `REGRESSION_SUITES`. All tests run through ctest only.

| # | Test | Fails on base? |
|---|---|---|
| T1 | **Remote leftover is not under a restored tab.** In the suite's temp `TMPDIR`, build a dead store as in QA `leftover.cpp`: a child process creates a `RemoteFileStore` and a copy, then calls `_exit` without running destructors. Write a draft whose `originalFilePath` is that copy, with text "edited". Run the startup sequence from `main.cpp`, through a test seam or by calling the same functions in the same order. Check: no open tab's `filePath()` is under the dead store directory; an untitled tab holds "edited"; the notice names the path. | Yes |
| T2 | **Live store untouched.** A store created and held by the test (its `.owner` locked), with a copy, exists unchanged after the startup sequence; and a remote open after startup creates the window's store normally. | No (guard) |
| T3 | **Unsynced leftover is kept and reported.** Same setup as T1, plus an `<n>.unsynced` marker. The copy is in `unsynced-remote-copies/`, the notice lists it, and the draft text is in an untitled tab. | Yes (today the tab points at the moved path) |
| T4 | **Draft round trip with U+FEFF**, existing `draftKeepsLeadingFeff`: QEXPECT_FAIL is removed. Add cases for two leading U+FEFF and for U+FEFF mid-text and at the end. | Yes |
| T5 | **Old raw draft recovered.** Write a draft file by hand with a raw `EF BB BF` at the start of `"text"`, as 1.1.6 does, then restore. The text starts with U+FEFF. Also a draft file that starts with a file BOM: restored normally, not moved to `corrupt/`. | Yes |
| T6 | **Escaping is lossless and valid.** A property test over random JSON objects of strings containing U+FEFF, U+FFFE, U+0000, U+2028, surrogate pairs and quotes: `fromJson(prepareJsonForParse(escapeRawFeff(toJson(o))))` equals `o`, and parses with no error. Plus a corrupt draft (truncated JSON) is still moved to `corrupt/`. | No (guard) |

Also: the full Release ctest, and an ASan/UBSan run of `test_restore_safety`, `test_a2_leading_feff`, `test_d2*`, `test_c2*` (remote) and the session/draft suites (`t1_*`, `i1`, `s1`), with zero sanitizer reports.

## 6. Blast radius and rollback

- **Blast radius:**
  - startup order, for the leftover sweep only;
  - draft read and write.
  - If the escape were wrong, drafts could fail to parse and be moved to `corrupt/`. They would not be lost, because `corrupt/` keeps them, but the text would not be restored. T5, T6 and C4 guard this.
  - If the order were wrong for the live store, a live copy could be deleted. C1 and T2 guard this; a live store holds its owner lock from its constructor, and the window's own store is only created later, on the first remote open.
- **Rollback:** revert the merge. Drafts written by 1.1.7 are read by 1.1.6 with the same values, except that a leading U+FEFF is dropped again, as 1.1.6 does today. Nothing to migrate.

## 7. Open questions

- **Q1.** After a crash, should a restored remote draft name the remote file (`user@host:/path`) in its notice, rather than the temp path? The remote link is not stored today, so the name cannot be recovered without the backlog spec. **Proposed: no; leave it to that spec.**

## 8. Tasks and definition of done

One workstream, branch `fix/e4-restore-safety`, stacked after E3 (Batch E → release 1.1.7).

1. Commit T1–T6 as failing or guard tests (`test(...)`), with the failing output recorded.
2. S1, the sweep before the restore (`fix(...)`).
3. S2–S5, the U+FEFF escape on draft write and read (`fix(...)`).
4. S6, the docs.

**DoD:**
- T1–T6 pass.
- Full Release ctest green.
- ASan/UBSan list above: 0 reports.
- `check_function_length` OK, and no touched function over 50 lines.
- The PR shows the failing output for T1, T3, T4 and T5 before the fix.
- C1–C5 each cited with the test that proves it.
- Draft files of 1.1.7 parse in a 1.1.6 build: a manual check, recorded in the PR.
