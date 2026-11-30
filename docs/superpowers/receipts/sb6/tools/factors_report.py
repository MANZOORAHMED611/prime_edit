#!/usr/bin/env python3
"""Summarise factors/*.jsonl: B, open time, settle, Ctrl+End, peak/settled factors."""
import json
import sys
from pathlib import Path

MIB = 1024 * 1024


def summary(path: Path, data_dir: Path) -> str:
    rows = [json.loads(line) for line in path.read_text().splitlines() if line.strip()]
    ev = {}
    for r in rows:
        ev.setdefault(r["event"] + ":" + r.get("label", ""), []).append(r)
    name = path.name.split("_", 1)[1].removesuffix(".jsonl")
    size = (data_dir / name).stat().st_size
    b = ev["rss:B"][0]["status"]["VmRSS"]
    op = ev["open:"][0]
    settled = ev["settled:"][0]
    end = ev["keys:"][0]["ms"][0] if "keys:" in ev else None
    fin = ev.get("rss:settled", [{"status": {}}])[0]["status"]
    hwm, rss = fin.get("VmHWM", 0), fin.get("VmRSS", 0)
    sb = [t for t in ev.get("status_bar:", [{}])[0].get("texts", []) if "Ln" not in t][:3]
    open_settle = settled["settled_ms"] - op["t_ms"] + op["first_paint_ms"] if settled["settled_ms"] else None
    return (f"{path.name}: size={size/MIB:.1f}MiB B={b/1024:.1f}MiB "
            f"open_first_paint={op['first_paint_ms']:.0f}ms (openFile call {op['call_ms']:.0f}ms) "
            f"open_settled~{open_settle:.0f}ms ctrl_end={end}ms "
            f"peak={hwm/1024:.1f}MiB (B+{(hwm-b)/1024:.1f}, factor {(hwm-b)*1024/size:.2f}) "
            f"settled={rss/1024:.1f}MiB (B+{(rss-b)/1024:.1f}, factor {(rss-b)*1024/size:.2f}) "
            f"status_bar={sb}")


def main() -> None:
    fdir = Path(sys.argv[1])
    for p in sorted(fdir.glob("*.jsonl")):
        try:
            print(summary(p, Path(sys.argv[2])))
        except (KeyError, IndexError, TypeError) as exc:
            print(f"{p.name}: incomplete ({exc!r})")


if __name__ == "__main__":
    main()
