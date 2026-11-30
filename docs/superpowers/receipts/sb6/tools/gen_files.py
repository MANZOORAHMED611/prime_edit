#!/usr/bin/env python3
"""Generate SB6 measurement inputs into DIR (deterministic content)."""
import sys
from pathlib import Path


def json_line(size: int) -> bytes:
    """One minified JSON line of exactly `size` bytes, no trailing newline."""
    parts, n, i = [b"["], 1, 0
    while True:
        item = b'{"id":%d,"name":"item%d","ok":true},' % (i, i)
        if n + len(item) + 1 > size:
            break
        parts.append(item)
        n += len(item)
        i += 1
    body = b"".join(parts).rstrip(b",")
    pad = size - len(body) - 1
    body += b"," + b'"' + b"x" * (pad - 3) + b'"' if pad >= 4 else b" " * pad
    return body + b"]"


def numbered_lines(size: int, width: int = 80) -> bytes:
    """`size` bytes of `width`-byte numbered lines (LF)."""
    line_count = size // width
    out = bytearray()
    for k in range(line_count):
        out += (b"line %010d " % k).ljust(width - 1, b"a") + b"\n"
    return bytes(out)


def main() -> None:
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for kib in (64, 256, 512, 1024):
        data = json_line(kib * 1024)
        assert len(data) == kib * 1024 and b"\n" not in data
        (out / f"line_{kib}k.json").write_bytes(data)
    (out / "line_5m.txt").write_bytes(json_line(5 * 1024 * 1024))


if __name__ == "__main__":
    main()
