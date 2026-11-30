#!/usr/bin/env python3
"""Generate the SB6 large inputs into DIR. Usage: gen_big.py DIR NAME..."""
import sys
from pathlib import Path

MIB = 1024 * 1024


def lines(size: int, width: int, text: str = "line", enc: str = "utf-8") -> bytes:
    """About `size` bytes of numbered lines `width` encoded bytes wide."""
    out = bytearray()
    k = 0
    while len(out) < size:
        head = f"{text} {k:010d} ".encode(enc)
        filler = "a".encode(enc) if enc != "cp1256" else "ب".encode(enc)
        nl = "\n".encode(enc)
        pad = (width - len(head) - len(nl)) // len(filler)
        out += head + filler * pad + nl
        k += 1
    return bytes(out[:size - (size % len("\n".encode(enc)))])


def elixir(size: int) -> bytes:
    block = (
        "defmodule Sample{k} do\n"
        "  @moduledoc \"\"\"\n  Module {k} for the G-5 measurement.\n  \"\"\"\n"
        "  def run(x) when is_integer(x) do\n"
        "    # comment {k}\n"
        "    Enum.map(1..x, fn i -> i * {k} end)\n"
        "  end\nend\n\n"
    )
    out = bytearray()
    k = 0
    while True:
        chunk = block.replace("{k}", str(k)).encode()
        if len(out) + len(chunk) > size:
            return bytes(out)
        out += chunk
        k += 1


GEN = {
    "u8_1m.txt": lambda: lines(1 * MIB, 80),
    "u8_20m.txt": lambda: lines(20 * MIB, 80),
    "u8_40m.txt": lambda: lines(40 * MIB, 80),
    "u8_50m.txt": lambda: lines(50 * MIB, 80),
    "u8_100m.txt": lambda: lines(100 * MIB, 80),
    "u8_100m_long.txt": lambda: lines(100 * MIB, 8000),
    "u8_500m.txt": lambda: lines(500_000_000, 80),
    "u8_1100m.txt": lambda: lines(1_100_000_000, 80),
    "cp1256_100m.txt": lambda: lines(100 * MIB, 80, "سطر", "cp1256"),
    "utf16le_100m.txt": lambda: b"\xff\xfe" + lines(100 * MIB - 2, 160, "line", "utf-16-le"),
    "rule_20m.ex": lambda: elixir(20 * MIB - 4096),
}


def main() -> None:
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for name in sys.argv[2:]:
        data = GEN[name]()
        (out / name).write_bytes(data)
        print(name, len(data))


if __name__ == "__main__":
    main()
