#!/usr/bin/env python3
"""Regression tests for the initial NS32016 instruction decoder."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def run(commands):
    result = subprocess.run(
        [str(SIM)],
        input="\n".join(commands + ["exit", ""]),
        text=True,
        capture_output=True,
        check=True,
        timeout=60,
    )
    return result.stdout

def values(output, register):
    return [
        int(v, 16)
        for v in re.findall(
            rf"\b{register}:\t([0-9A-Fa-f]+)", output
        )
    ]

def deposit_program(address, data):
    return [
        f"deposit {address+i:X} {byte:02X}"
        for i, byte in enumerate(data)
    ]

# Exercise every condition code with all 32 combinations
# of the five condition flags.
commands = []
expected = []

for flags in range(32):
    c, l, f, z, n = (
        bool(flags & (1 << bit)) for bit in range(5)
    )

    psr = c | (l << 2) | (f << 5) | (z << 6) | (n << 7)

    conditions = (
        z, not z,
        c, not c,
        l, not l,
        n, not n,
        f, not f,
        not l and not z, l or z,
        not n and not z, n or z,
        True, False,
    )

    for cc, taken in enumerate(conditions):
        commands += deposit_program(
            0x1000, [(cc << 4) | 0x0A, 0x04]
        )
        commands += [
            f"deposit psr {psr:X}",
            "deposit pc 1000",
            "step",
            "examine pc",
        ]
        expected.append(0x1004 if taken else 0x1002)

output = run(commands)
assert values(output, "PC") == expected
print(f"Conditional branches: {len(expected)}/512 PASS")

# Displacements are relative to the instruction's initial PC.
cases = [
    ([0x3F], 63),
    ([0x40], -64),
    ([0x7F], -1),
    ([0x9F, 0xFF], 8191),
    ([0xA0, 0x00], -8192),
    ([0xC0, 0x01, 0x00, 0x00], 65536),
    ([0xFF, 0xFF, 0x00, 0x00], -65536),
]

commands = []
expected = []

for encoded, displacement in cases:
    commands += deposit_program(0x20000, [0xEA] + encoded)
    commands += [
        "deposit pc 20000",
        "step",
        "examine pc",
    ]
    expected.append(0x20000 + displacement)

assert values(run(commands), "PC") == expected
print(f"Signed displacement decoding: {len(cases)}/{len(cases)} PASS")

# LPRW MOD, immediate; LPRD SB, immediate;
# LPRD SB, R3; NOP; reserved operand encoding.
program = bytes.fromhex(
    "ED A7 00 10 "
    "6F A5 00 80 13 1C "
    "6F 1D "
    "A2 "
    "5F 98"
)

commands = deposit_program(0x30000, program)
commands += [
    "deposit r3 12345678",
    "deposit pc 30000",
    "step",
    "examine mod",
    "examine pc",
    "step",
    "examine sb",
    "examine pc",
    "step",
    "examine sb",
    "examine pc",
    "step",
    "examine pc",
    "step",
    "examine pc",
]

output = run(commands)

assert values(output, "MOD") == [0x0010]
assert values(output, "SB") == [0x80131C, 0x12345678]
assert values(output, "PC") == [
    0x30004, 0x3000A, 0x3000C, 0x3000D, 0x3000D
]
assert "Instruction or CPU feature not implemented" in output

print("Processor register loads: PASS")
print("NOP instruction: PASS")
print("Unsupported instruction stop and PC preservation: PASS")
print("ALL CPU TESTS PASSED")
