#!/usr/bin/env python3
"""NS32016 general operand and arithmetic regression tests."""

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def word(value):
    return value.to_bytes(2, "little")

def general(op, size, src, dst):
    return word((src << 11) | (dst << 6) |
                (op << 2) | (size - 1))

def quick(op, size, value, gen):
    return word((gen << 11) | ((value & 15) << 7) |
                (op << 4) | 0x0C | (size - 1))

def run(program, commands):
    deposits = [
        f"deposit {0x1000+i:X} {value:02X}"
        for i, value in enumerate(program)
    ]

    return subprocess.run(
        [str(SIM)],
        input="\n".join(deposits + commands + ["exit", ""]),
        capture_output=True,
        text=True,
        check=True,
        timeout=30,
    ).stdout

def verify(output, expected):
    for reg, value in expected.items():
        assert f"{reg}:\t{value}" in output, (reg, value, output)

program = (
    general(5, 4, 0x14, 0) + bytes.fromhex("12 34 56 78") +
    general(5, 4, 0, 0x15) + bytes.fromhex("86 00") +
    general(5, 4, 0x15, 1) + bytes.fromhex("86 00") +
    general(5, 1, 0x14, 1) + bytes.fromhex("AB") +
    quick(5, 4, -1, 2) +
    quick(0, 4, 1, 2) +
    quick(1, 4, 0, 2) +
    general(5, 2, 0x1D, 5) + bytes.fromhex("63 00") +
    general(5, 4, 0x10, 6) + bytes.fromhex("00 00") +
    general(5, 4, 0, 0x17) +
    general(5, 4, 0x17, 7) +
    general(5, 4, 0x16, 3) + bytes.fromhex("01 00")
)

output = run(program, [
    "deposit r3 1",
    "deposit r4 600",
    "deposit fp 700",
    "deposit sp0 900",
    "deposit mod 800",
    "deposit 700 00",
    "deposit 701 06",
    "deposit 702 00",
    "deposit 703 00",
    "deposit 804 50",
    "deposit 805 07",
    "deposit 754 00",
    "deposit 755 06",
    "deposit pc 1000",
    "step 12",
    "examine r0",
    "examine r1",
    "examine r2",
    "examine r3",
    "examine r5",
    "examine r6",
    "examine r7",
    "examine sp0",
    "examine psr",
    "examine 600-603",
])

verify(output, {
    "R0": "12345678",
    "R1": "123456AB",
    "R2": "00000000",
    "R3": "12345678",
    "R5": "00001234",
    "R6": "12345678",
    "R7": "12345678",
    "SP0": "00000900",
    "PSR": "0041",
})

for addr, value in enumerate(("78", "56", "34", "12"), 0x600):
    assert f"{addr:X}:\t{value}" in output

print("Transfers and little-endian memory: PASS")
print("Partial register writes: PASS")
print("Scaled register indexing: PASS")
print("Indirect and external addressing: PASS")
print("Stack push/pop: PASS")
print("Quick arithmetic and condition flags: PASS")

# ACB loops until R2 reaches zero, then JUMP transfers control.
program = (
    quick(5, 4, 3, 2) +
    quick(4, 4, -1, 2) + b"\x00" +
    quick(7, 4, 4, 0x0C) + b"\x00"
)

output = run(program, [
    "deposit r4 2000",
    "deposit pc 1000",
    "step 5",
    "examine pc",
    "examine r2",
])

verify(output, {"PC": "00002000", "R2": "00000000"})
print("ACB loop and indirect JUMP: PASS")

# Confirm that unresolved IPL hardware accesses cannot corrupt RAM.
program = quick(5, 1, 1, 0x15) + bytes.fromhex("C0 7F FE 00")

output = run(program, [
    "deposit 7FFE00 55",
    "deposit pc 1000",
    "step",
    "examine pc",
    "examine 7FFE00",
])

verify(output, {"PC": "00001000", "7FFE00": "55"})
assert "Unimplemented hardware register access" in output

print("Unimplemented IPL alias protection: PASS")
print("ALL OPERAND TESTS PASSED")
