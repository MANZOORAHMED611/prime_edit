# SB6 release-candidate identity

- **Code tree measured by the final suite runs** (`close.release.log`, `close.asan.log`): `2bd1632`. `b1cd3d4` adds receipts only.
- **Final suites:** Release 36 of 36; ASan/UBSan 36 of 36 (`UBSAN_OPTIONS=halt_on_error=1 ASAN_OPTIONS=halt_on_error=1:detect_leaks=1 ctest -V`). The sanitizer grep (`ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:`) over `close.asan.log` gives 0 (re-counted by the orchestrator).
- **Candidate package** `prime-edit_1.1.0_amd64.deb` (not committed):
  - Version 1.1.0
  - sha256 `afb30243ab187effbccbdd8710c2632f6146a9528bea38d5cfea0d691cc17eb0`
  - Packaged `usr/bin/prime-edit` sha256 `b433c1e21a3d3bec0376ee39fb37fc0d5fdb351ad01748ea682ad40779d1dd85`, equal to a fresh Release build of `2bd1632` (builder's check; the SB6 gate also found stripped-code identity with its own HEAD build).
