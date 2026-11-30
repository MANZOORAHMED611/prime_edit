# SB6 release-candidate identity

- **Code tree measured by the final suite runs** (`close.release.log`, `close.asan.log`): `2bd1632`. `b1cd3d4` adds receipts only.
- **Final suites:** Release 36 of 36; ASan/UBSan 36 of 36 (`UBSAN_OPTIONS=halt_on_error=1 ASAN_OPTIONS=halt_on_error=1:detect_leaks=1 ctest -V`). The sanitizer grep (`ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:`) over `close.asan.log` gives 0 (re-counted by the orchestrator).
- **Candidate package** `prime-edit_1.1.0_amd64.deb` (not committed):
  - Version 1.1.0
  - sha256 `afb30243ab187effbccbdd8710c2632f6146a9528bea38d5cfea0d691cc17eb0`
  - Packaged `usr/bin/prime-edit` sha256 `b433c1e21a3d3bec0376ee39fb37fc0d5fdb351ad01748ea682ad40779d1dd85`, equal to a fresh Release build of `2bd1632` (builder's check; the SB6 gate also found stripped-code identity with its own HEAD build).

## Rebuild after the fix PRs (2026-11-30)

- **Code tree:** `4ab7651` on `sb6/integration` (PRs #25–#29 merged, then the release-notes commit).
- **Suites:** Release 41 of 41 offscreen on that tree. ASan/UBSan passed in CI on `fix/review-batch2` at `5e2f7fd`, which has the same code as `4ab7651` (only `RELEASE_NOTES.md` differs).
- **Package** `prime-edit_1.1.0_amd64.deb`, built with `tools/build_deb.sh` from a fresh Release build of `4ab7651`:
  - Version 1.1.0
  - sha256 `b68ba2197c0164891edec74039c892a617cf503fca2cd055dfa7f7d871069b6b`
  - Packaged `usr/bin/prime-edit` sha256 `193e21df748113069b27480e9f0326640cace9b0fb0732929c670fcbf4a040e7`
- Supersedes the candidate above (`afb30243…`).

## Rebuild without the placeholder icon (2026-11-30)

- The package above also installed the pre-rebrand placeholder SVG as `hicolor/scalable/apps/prime-edit.svg`, which launchers show instead of the PrimeEdit PNG. Fixed on `sb6/integration`, with the new `package_icons` test.
- **Suites:** Release 42 of 42 offscreen.
- **Package** sha256 `34ac1fda0b49eeabbd8c77438f874129436a7a2e15300dd2d18ec06758bd263e`. Packaged `usr/bin/prime-edit` is unchanged: sha256 `193e21df748113069b27480e9f0326640cace9b0fb0732929c670fcbf4a040e7`.
- Supersedes `b68ba219…`.
