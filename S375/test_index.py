#!/usr/bin/env python3
"""NS32016 array index calculation regression tests."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"


def opcode(size, reg, length, index, extensions=b""):
    size_code = {1: 0, 2: 1, 4: 3}[size]

    word = (
        (length << 11) |
        (index << 6) |
        (reg << 3) |
        4 |
        size_code
    )

    return bytes([
        0x2E,
        word & 0xFF,
        word >> 8,
    ]) + extensions


def immediate(size, reg, length, index):
    return opcode(
        size, reg, 0x14, 0x14,
        length.to_bytes(size, "big") +
        index.to_bytes(size, "big")
    )


def run_case(name, program, setup, expected, steps=1):
    expected = dict(expected)
    expected["PC"] = 0x1000 + len(program)
    expected["PSR"] = 0xE5

    commands = [
        "deposit pc 1000",
        "deposit psr E5",
    ]

    commands += [
        f"deposit {0x1000+i:X} {b:02X}"
        for i, b in enumerate(program)
    ]

    commands += setup
    commands += [f"step {steps}"]
    commands += [f"examine {r}" for r in expected]
    commands += ["exit", ""]

    result = subprocess.run(
        [str(SIM)],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        timeout=10,
        check=True,
    )

    output = result.stdout + result.stderr

    assert "Step expired" in output, output

    for reg, value in expected.items():
        match = re.search(
            rf"\b{reg}:\s*([0-9A-Fa-f]+)",
            output
        )

        assert match, output

        actual = int(match.group(1), 16)

        assert actual == value, (
            f"{name}: {reg}: "
            f"expected {value:X}, got {actual:X}\n"
            + output
        )

    print(f"{name}: PASS")


run_case(
    "INDEXB basic calculation",
    immediate(1, 0, 4, 3),
    ["deposit r0 2"],
    {"R0": 13}
)

run_case(
    "INDEXB unsigned byte operands",
    immediate(1, 1, 255, 255),
    ["deposit r1 1"],
    {"R1": 511}
)

run_case(
    "INDEXW unsigned word operands",
    immediate(2, 2, 65535, 65535),
    ["deposit r2 1"],
    {"R2": 131071}
)

run_case(
    "INDEXD doubleword operands",
    immediate(4, 3, 100000, 50000),
    ["deposit r3 3"],
    {"R3": 350003}
)

run_case(
    "INDEXB uses full 32-bit accumulator",
    immediate(1, 4, 1, 1),
    ["deposit r4 12345678"],
    {"R4": 0x2468ACF1}
)

run_case(
    "INDEXD 32-bit arithmetic wraparound",
    immediate(4, 5, 1, 2),
    ["deposit r5 FFFFFFFF"],
    {"R5": 0}
)

run_case(
    "INDEXD maximum unsigned dimension",
    immediate(4, 6, 0xFFFFFFFF, 0x12345678),
    ["deposit r6 12345678"],
    {"R6": 0x12345678}
)

run_case(
    "INDEXB register operands and zero extension",
    opcode(1, 0, 1, 2),
    [
        "deposit r0 2",
        "deposit r1 AABBCC04",
        "deposit r2 DDEEFF03",
    ],
    {
        "R0": 13,
        "R1": 0xAABBCC04,
        "R2": 0xDDEEFF03,
    }
)

run_case(
    "INDEXW memory operands",
    opcode(2, 4, 8, 9, b"\x00\x00"),
    [
        "deposit r0 2000",
        "deposit r1 3000",
        "deposit r4 2",
        "deposit 2000 04",
        "deposit 2001 01",
        "deposit 3000 03",
        "deposit 3001 00",
    ],
    {
        "R4": 525,
        "R0": 0x2000,
        "R1": 0x3000,
        "2000": 4,
        "2001": 1,
        "3000": 3,
        "3001": 0,
    }
)

run_case(
    "INDEXB stack operands",
    opcode(1, 0, 0x17, 0x17),
    [
        "deposit r0 2",
        "deposit sp0 4000",
        "deposit 4000 04",
        "deposit 4001 03",
    ],
    {
        "R0": 13,
        "SP0": 0x4002,
    }
)

run_case(
    "INDEXD accumulator aliases input operand",
    opcode(4, 0, 0, 1),
    [
        "deposit r0 4",
        "deposit r1 3",
    ],
    {
        "R0": 23,
        "R1": 3,
    }
)

run_case(
    "Multidimensional array indexing",
    immediate(1, 0, 4, 3) +
    immediate(1, 0, 6, 4),
    ["deposit r0 2"],
    {"R0": 95},
    steps=2
)

print("ALL INDEX INSTRUCTION TESTS PASSED")
