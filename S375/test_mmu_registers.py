#!/usr/bin/env python3
"""NS32082 breakpoint register access regression tests."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def mmu_instruction(selector, reg, store=False):
    word = (reg << 11) | (selector << 7)
    word |= 0x4f if store else 0x4b
    return bytes([0x1e, word & 255, word >> 8])

program = b"".join([
    mmu_instruction(0, 1),
    mmu_instruction(1, 2),
    mmu_instruction(11, 3),
    mmu_instruction(0, 4, True),
    mmu_instruction(1, 5, True),
    mmu_instruction(11, 6, True),

    # Exact instructions encountered in UNIX panic handler.
    # SMR BPR0, 0x44(R0)
    # SMR BPR1, 0x48(R0)
    bytes.fromhex("1E 4F 40 80 44"),
    bytes.fromhex("1E CF 40 80 48"),
])

commands = [
    f"deposit {0x1000+i:X} {b:02X}"
    for i, b in enumerate(program)
]

commands += [
    "deposit cfg 4",
    "deposit msr 0",
    "deposit r0 2000",
    "deposit r1 FFFFFFFF",
    "deposit r2 A7ABCDEF",
    "deposit r3 89FEDCBA",
    "deposit pc 1000",
    "step 8",
    "examine pc",
    "examine r4",
    "examine r5",
    "examine r6",
    "examine bpr0",
    "examine bpr1",
    "examine bcnt",
    "examine 2044-204B",
    "reset cpu",
    "examine bpr0",
    "examine bpr1",
    "examine bcnt",
    "exit",
    ""
]

result = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    capture_output=True,
    text=True,
    timeout=10,
    check=True,
)

out = result.stdout
print(out)

assert "Step expired" in out, out
assert "PC:\t0000101C" in out, out
assert "R4:\tFCFFFFFF" in out, out
assert "R5:\tA0ABCDEF" in out, out
assert "R6:\t00FEDCBA" in out, out

print("BPR0 implemented-bit mask: PASS")
print("BPR1 implemented-bit mask: PASS")
print("BCNT 24-bit register: PASS")

expected = bytes.fromhex("FF FF FF FC EF CD AB A0")

for i, value in enumerate(expected):
    assert re.search(
        rf"{0x2044+i:X}:\s+{value:02X}\b", out
    ), out

print("Original UNIX panic-handler SMR instructions: PASS")

for reg, initial in [
    ("BPR0", 0xfcffffff),
    ("BPR1", 0xa0abcdef),
    ("BCNT", 0x00fedcba),
]:
    values = re.findall(
        rf"{reg}:\s+([0-9A-Fa-f]+)", out
    )
    assert [int(v, 16) for v in values] == [initial, 0], out

print("SIMH MMU register visibility: PASS")
print("MMU register reset: PASS")
print("ALL MMU REGISTER ACCESS TESTS PASSED")
