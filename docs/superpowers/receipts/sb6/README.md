# SB6 receipts (Scintilla migration, integration verification)

Text receipts behind the SB6 delivery. Local paths are scrubbed to `<repo>`,
`<home>`, `<scratch>`. The candidate .deb and the generated large inputs are not
committed.

All app measurements ran offscreen (`QT_QPA_PLATFORM=offscreen`) in scratch
profiles, through the preload shim `tools/peb_shim.cpp` driven by
`tools/peb_run.sh` (build the shim with g++ against the system Qt 6 Widgets).
One JSON line per event; times are ms since launch.

| Path | What |
|---|---|
| `lsweep/`, `lsweep/extra/`, `lsweep/control/` | §3.5.3 L sweep (64 KiB-1 MiB; 16-64 KiB; plain-text and 1.0.2 controls) |
| `g4/`, `final_g4/`, `final_g4b/` | G4 startup and idle RSS, 1.1.0 vs 1.0.2, alternating runs |
| `factors/`, `factors_uptime.txt`, `g1rerun/` | §3.5.2 factors, G1/G2 open, Ctrl+End, 1.1 GB, G-5 (in-process `open:`) |
| `final_g12/` | G1/G2 with the pinned invocation on the final tree (`head.txt`: SHA, binary, load) |
| `g3/` | G3 40 MiB save VmRSS delta |
| `r5/` | R5 draft restore with a 5 MiB line |
| `strace/save_excerpt.txt`, `p111/` | P1.12 and P1.11 strace receipts |
| `rehearsal/` | §7.3 rollback rehearsal both directions; `report_final.txt` is the final tree |
| `foldcheck/` | Select All fold finding (before PR #21) |
| `suite1.*`, `final.*`, `final2.*`, `close.*` | full suite logs, Release and strict ASan, per tree |
| `tools/` | shim, runners, generators, report scripts, `build_deb.sh`, `sc7_receipts.sh` (xvfb only; waived) |
