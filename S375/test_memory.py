#!/usr/bin/env python3
"""Regression tests for the Symmetric 375 physical memory subsystem."""

import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIM = ROOT / "BIN" / "s375"

pattern = bytes(range(256)) * 32

with tempfile.TemporaryDirectory(prefix="s375-test-") as tmp:
    tmp = Path(tmp)

    valid = tmp / "valid.bin"
    short = tmp / "short.bin"
    long = tmp / "long.bin"

    valid.write_bytes(pattern)
    short.write_bytes(b"\x55" * 8191)
    long.write_bytes(b"\xAA" * 8193)

    commands = "\n".join([
        "deposit 1000 A5",
        "examine 1000",
        "deposit 7FFFFF 5A",
        "examine 7FFFFF",
        "examine 800000",
        "examine 802000",
        f"load -r {valid}",
        "deposit 800000 FF",
        f"load -r {short}",
        f"load -r {long}",
        "reset cpu",
        "examine 1000",
        "examine 800000-801FFF",
        "exit",
        "",
    ])

    result = subprocess.run(
        [str(SIM)],
        input=commands,
        text=True,
        capture_output=True,
        check=True,
        timeout=30,
    )

    output = result.stdout

    assert output.count("1000:\tA5") == 2
    print("RAM read/write and reset persistence: PASS")

    assert "7FFFFF:\t5A" in output
    print("RAM upper boundary: PASS")

    assert output.count("Address space exceeded") == 2
    print("Unmapped address handling: PASS")

    assert "Read only argument" in output
    print("ROM write protection: PASS")

    assert output.count("Loaded 8192 ROM bytes") == 1
    print("Invalid ROM size rejection: PASS")

    records = re.findall(
        r"\b([0-9A-Fa-f]{6}):[ \t]+([0-9A-Fa-f]{2})\b",
        output,
    )

    records = [
        (int(addr, 16), int(value, 16))
        for addr, value in records
        if 0x800000 <= int(addr, 16) < 0x802000
    ]

    assert [a for a, _ in records] == list(
        range(0x800000, 0x802000)
    )
    assert bytes(v for _, v in records) == pattern

    print("Complete ROM contents and reset persistence: PASS")
    print("ALL MEMORY TESTS PASSED")
