# Restore safety: remote leftovers and a leading U+FEFF in drafts

**Status:** Approved (Umar round 2, scoped re-check)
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
- **The bug today (measured on Qt 6.2.4, Umar round 1):** `QJsonDocument::fromJson` drops exactly one raw U+FEFF (UTF-8 `EF BB BF`) at the start of a JSON string, and only when that string contains no escape sequence. A leading U+FEFF in a string with any escape (`\n`, `\"`, `\\`) survives, as does one directly after an escape, mid-text or at the end; two raw leading U+FEFF come back as one; an escaped `\ufeff` always survives. `toJson` writes the character raw. So the loss hits single-line drafts with no quote or backslash, such as `\ufeffdraft`.
- **The fix, in two parts:**
  - **Writing:** every draft entry is written with each raw `EF BB BF` in the serialized JSON replaced by the six ASCII bytes `\ufeff`.
  - **Reading:** before parsing a draft entry, a leading file BOM is removed, and every other raw `EF BB BF` is replaced with `\ufeff`.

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
- **No format change.** `\ufeff` and a raw `EF BB BF` are the same JSON value (RFC 8259 §7), so every PrimeEdit version reads the new files the same way, and only the Qt bug behaved differently.
- **The replacement only touches strings.** In UTF-8, `EF BB BF` can only encode U+FEFF, and JSON whitespace outside strings is limited to space, tab, LF and CR. A raw `EF BB BF` in output that `toJson` produced can therefore only sit inside a string, so the replacement changes no structure.
- **Reading old files:** on input, the only other place the bytes can appear is a file BOM at offset 0, which Qt never writes, but an editor might. Qt 6.2.4 already parses such a file; the BOM is removed before the replacement only because `\ufeff` outside a string would be invalid JSON. Raw U+FEFF between tokens, or invalid UTF-8 next to it, is a parse error with and without the escape, so such a file still goes to `corrupt/` (C4).

## 3. Scope

**In:**

| # | Change | Location |
|---|---|---|
| S1 | Move the startup restore into the library so the order is testable. New `RemoteFileStore::KeepResult MainWindow::restoreStartupState()` (in prime-edit-core): runs `RemoteFileStore::recoverLeftovers()` (unchanged), then `Session::restoreDrafts`, then `Session::restoreFiles` when `Settings::restoreSession()`, and returns the sweep result. New `void MainWindow::reportRemoteLeftovers(const RemoteFileStore::KeepResult &)` shows today's notice (empty result: nothing). `main.cpp`'s `restoreAndOpen` becomes: `const auto leftovers = window.restoreStartupState(); openRequested(...); window.reportRemoteLeftovers(leftovers);` and the separate `recoverRemoteLeftovers()` call at `main.cpp:157` is removed. `MainWindow::recoverRemoteLeftovers()` stays as a thin wrapper (sweep + report) because `test_c2_remote.cpp:671, 703, 708` invoke it by name; nothing in `src/` calls it. | `src/main.cpp:115-121, 153-157`, `src/ui/mainwindow_remote.cpp:338-345`, `mainwindow.h` |
| S2 | Add `QByteArray FileUtils::escapeRawFeff(QByteArray json)`, which replaces every `EF BB BF` with `\ufeff`, and `QByteArray FileUtils::prepareJsonForParse(QByteArray bytes)`, which removes a leading `EF BB BF` and then calls `escapeRawFeff`. | `src/utils/fileutils.{h,cpp}` |
| S3 | Draft writer: `writeFileAtomic(..., escapeRawFeff(QJsonDocument(obj).toJson()))`. | `session.cpp:553` |
| S4 | Draft reader: `fromJson(prepareJsonForParse(file.readAll()))`. | `session.cpp:384` |
| S5 | Remove the `QEXPECT_FAIL` from `draftKeepsLeadingFeff` (line 244) and rewrite its comment (lines 218-226) to say the escape in the draft writer and reader keeps the character, citing this spec. | `tests/regression/test_a2_leading_feff.cpp:218-226, 244` |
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

Test-first. Each test fails on `958edde`, except T2, T6, T4(c)–(e) and T5(b), which are guards for behaviour that must not change. New suite: `test_restore_safety`, registered in `REGRESSION_SUITES`. All tests run through ctest only.

| # | Test | Fails on base? |
|---|---|---|
| T1 | **Remote leftover is not under a restored tab.** In the suite's temp `TMPDIR`, build a dead store as in QA `leftover.cpp`: a child process creates a `RemoteFileStore` and a copy, then calls `_exit` without running destructors. Write a draft whose `originalFilePath` is that copy, with text "edited". Call `MainWindow::restoreStartupState()` (S1), the same function `main.cpp` calls, then `reportRemoteLeftovers` with its result. Check: no open tab's `filePath()` is under the dead store directory; an untitled tab holds "edited"; the notice names the path. | Yes |
| T2 | **Live store untouched.** A store created and held by the test (its `.owner` locked), with a copy, exists unchanged after the startup sequence; and a remote open after startup creates the window's store normally. | No (guard) |
| T3 | **Unsynced leftover is kept and reported.** Same setup as T1 (through `restoreStartupState()`), plus an `<n>.unsynced` marker. The copy is in `unsynced-remote-copies/`, the notice lists it, and the draft text is in an untitled tab. | Yes (today the tab points at the moved path) |
| T4 | **Draft round trip with U+FEFF.** (a) Existing `draftKeepsLeadingFeff`, text `\ufeffdraft` (no escapable character), QEXPECT_FAIL removed: fails on base. (b) Two leading U+FEFF, no escapable character: fails on base (one comes back). (c) U+FEFF mid-text, (d) at the end, (e) leading U+FEFF in a multi-line text: guards, pass on base. | (a), (b) yes; (c)–(e) guards |
| T5 | **Old raw draft recovered.** (a) Write a draft file by hand, as 1.1.6 does, with a raw `EF BB BF` at the start of a `"text"` that has no escapable character, then restore: the text starts with U+FEFF. (b) A draft file that starts with a file BOM: restored normally, not moved to `corrupt/`. | (a) yes; (b) guard |
| T6 | **Escaping is lossless and valid.** A property test over random JSON objects of strings containing U+FEFF, U+FFFE, U+0000, U+2028, surrogate pairs and quotes: `fromJson(prepareJsonForParse(escapeRawFeff(toJson(o))))` equals `o`, and parses with no error. Plus a corrupt draft (truncated JSON) is still moved to `corrupt/`. | No (guard) |

Also, exact commands (from the build directory):

- Release: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DOPENGL_INCLUDE_DIR=/usr/include && cmake --build build -j8 && cd build && QT_QPA_PLATFORM=offscreen ctest -j8 --output-on-failure` — all suites pass.
- ASan/UBSan: configure `build-asan` with `-DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-g1 -fsanitize=address,undefined -fno-omit-frame-pointer"`, build, then `cd build-asan && UBSAN_OPTIONS=halt_on_error=1 ASAN_OPTIONS=halt_on_error=1:detect_leaks=1 QT_QPA_PLATFORM=offscreen ctest -j4 --output-on-failure -R 'restore_safety|a2_leading_feff|c2_remote|d2|t1_|i1|s1|retire_recovery' 2>&1 | tee asan.log`; then `grep -cE 'ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:' asan.log` prints 0.
- Tests only through ctest; never execute a test binary directly.

## 6. Blast radius and rollback

- **Blast radius:**
  - startup order, for the leftover sweep only;
  - draft read and write.
  - If the escape were wrong, drafts could fail to parse and be moved to `corrupt/`. They would not be lost, because `corrupt/` keeps them, but the text would not be restored. T5, T6 and C4 guard this.
  - If the order were wrong for the live store, a live copy could be deleted. C1 and T2 guard this; a live store holds its owner lock from its constructor, and the window's own store is only created later, on the first remote open.
- **Rollback:** revert the merge. Drafts written by 1.1.7 hold `\ufeff` escaped, which Qt 6.2.4 keeps, so the first read under 1.1.6 restores the character intact. It is lost only after 1.1.6 rewrites the draft (raw) and reads it back, which is today's behaviour. Nothing to migrate.

## 7. Open questions

- **Q1.** After a crash, should a restored remote draft name the remote file (`user@host:/path`) in its notice, rather than the temp path? The remote link is not stored today, so the name cannot be recovered without the backlog spec. **Proposed: no; leave it to that spec.**

## 8. Tasks and definition of done

One workstream, owner **Uthman** (backend and data), branch `fix/e4-restore-safety`, stacked after E3 (Batch E → release 1.1.7).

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
