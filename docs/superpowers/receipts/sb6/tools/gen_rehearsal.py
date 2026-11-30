#!/usr/bin/env python3
"""Rollback-rehearsal inputs (spec §7.3) into DIR."""
import shutil
import sys
from pathlib import Path

out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
(out / "arabic.txt").write_text("// تعليق بالعربية ✓\nمرحبا بالعالم\nhello مرحبا world\n", encoding="utf-8")
(out / "nbsp.txt").write_text("a b c\nprice: 100 SAR\n", encoding="utf-8")
(out / "crlf.txt").write_bytes(b"first line\r\nsecond line\r\nthird line\r\n")
shutil.copy(sys.argv[2], out / "sample.cpp")
