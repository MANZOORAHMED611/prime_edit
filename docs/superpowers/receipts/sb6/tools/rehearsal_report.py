#!/usr/bin/env python3
"""Compare a rehearsal direction: writer's tabs vs reader's restored tabs,
inputs vs restored text, and session/draft/settings state at each stage."""
import hashlib
import json
import sys
from pathlib import Path


def tabs(path: Path) -> dict:
    out = {}
    for line in path.read_text().splitlines():
        d = json.loads(line)
        if d["event"] == "tab":
            out[d["title"] + ":" + d["sha256"][:12]] = d
    return out


def expected(inputs: Path) -> dict:
    crlf = inputs.joinpath("crlf.txt").read_bytes().replace(b"\r\n", b"\n") + b" tail"
    return {
        "crlf.txt + ' tail' (LF in buffer)": hashlib.sha256(crlf).hexdigest(),
        "arabic.txt": hashlib.sha256(inputs.joinpath("arabic.txt").read_bytes()).hexdigest(),
        "nbsp.txt": hashlib.sha256(inputs.joinpath("nbsp.txt").read_bytes()).hexdigest(),
        "sample.cpp": hashlib.sha256(inputs.joinpath("sample.cpp").read_bytes()).hexdigest(),
    }


def state(profile_data: Path, profile_config: Path, root: str) -> None:
    pe = profile_data / "PrimeEdit" / "PrimeEdit"
    sess = json.loads((pe / "session.json").read_text())
    for f in sess["files"]:
        print(f"    session: {f['path'].replace(root, '')} bookmarks={f['bookmarks']} "
              f"foldedRegions={f['foldedRegions']}")
    for d in sorted((pe / "sessions" / "unsaved").glob("*.json")):
        j = json.loads(d.read_text())
        sha = hashlib.sha256(j["text"].encode()).hexdigest()
        print(f"    draft: title={j['title']!r} lineEnding={j['lineEnding']} "
              f"encoding={j['encoding']} original={j['originalFilePath'].replace(root, '')!r} "
              f"text_sha256={sha[:16]}")
    st = json.loads((profile_config / "PrimeEdit" / "PrimeEdit" / "settings.json").read_text())
    print(f"    settings: editor.wordWrap={st['editor']['wordWrap']} theme={st['theme']}")


def main() -> None:
    d = Path(sys.argv[1]); inputs = Path(sys.argv[2]); root = str(d) + "/"
    exp = expected(inputs)
    print("expected sha256:", {k: v[:16] for k, v in exp.items()})
    w, r = tabs(d / "write.jsonl"), tabs(d / "read.jsonl")
    for name, path in (("writer", d / "write.jsonl"), ("reader", d / "read.jsonl")):
        print(f"  {name} tabs:")
        for t in (w if name == "writer" else r).values():
            print(f"    {t['title']!r} utf8={t['utf8_bytes']} sha256={t['sha256'][:16]}")
    wanted = {t["sha256"] for t in w.values()}
    got = {t["sha256"] for t in r.values()}
    print("  restored text identical to writer's:", wanted == got,
          "| every expected text present:", set(exp.values()) <= got)
    print("  after write:"); state(d / "after_write/data", d / "after_write/config", root)
    print("  after reader quit (read 2):"); state(d / "profile/data", d / "profile/config", root)


if __name__ == "__main__":
    main()
