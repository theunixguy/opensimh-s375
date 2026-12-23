#!/usr/bin/env python3
"""NS32082 physical page-table and virtual memory tests."""

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def deposit(addr, data):
    return [
        f"deposit {addr+i:X} {byte:02X}"
        for i, byte in enumerate(data)
    ]

def longword(addr, value):
    return deposit(addr, value.to_bytes(4, "little"))

commands = []

# Level 1 table at 0x4000.
# Level 2 table at 0x5000.
commands += longword(0x4000, 0x5007)

# VA 0x1000 -> physical 0x8000 (instructions).
commands += longword(0x5020, 0x8007)

# VA 0x6000 -> physical 0x9000 (data).
commands += longword(0x50C0, 0x9007)

# MOVB R0,@0x6000
# MOVB @0x6000,R0
commands += deposit(0x8000, bytes.fromhex(
    "54 05 C0 00 60 00 "
    "14 A8 C0 00 60 00"
))

commands += [
    "deposit cfg 4",
    "deposit ptb0 4000",
    "deposit msr 20000",
    "deposit r0 AB",
    "deposit pc 1000",
    "step 2",
    "examine pc",
    "examine r0",
    "examine 9000",
    "examine 4000",
    "examine 5020",
    "examine 50C0",
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    text=True,
    capture_output=True,
    check=True,
    timeout=10
).stdout

print(output)

for expected in [
    "Step expired",
    "PC:\t0000100C",
    "R0:\t000000AB",
    "9000:\tAB",
    "4000:\t0F",
    "5020:\t0F",
    "50C0:\t1F"
]:
    assert expected in output, (expected, output)

print("Nonidentity instruction fetch: PASS")
print("Virtual memory read/write: PASS")
print("First-level reference bit: PASS")
print("Second-level reference bit: PASS")
print("Page modification bit: PASS")
print("ALL TRANSLATION TESTS PASSED")
