#!/usr/bin/env python3
"""NS32016 interlocked bit operation regression tests."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"


def opcode(size, set_bit, src, dst, extensions=b""):
    size_code = {1: 0, 2: 1, 4: 3}[size]
    operation = 7 if set_bit else 3

    word = (
        (src << 11) |
        (dst << 6) |
        (operation << 2) |
        size_code
    )

    return bytes([
        0x4E,
        word & 0xFF,
        word >> 8,
    ]) + extensions


def immediate(size, set_bit, offset, dst, extra=b""):
    mask = (1 << (size * 8)) - 1

    return opcode(
        size, set_bit, 0x14, dst,
        (offset & mask).to_bytes(size, "big") + extra
    )


def run_case(name, program, setup, expected,
             original_bit, steps=1):

    expected = dict(expected)
    expected["PC"] = 0x1000 + len(program)
    expected["PSR"] = 0xC5 | (0x20 if original_bit else 0)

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
    "SBITIB sets a clear bit",
    immediate(1, True, 3, 0),
    ["deposit r0 00000000"],
    {"R0": 8},
    0
)

run_case(
    "SBITIB reports an already-set bit",
    immediate(1, True, 3, 0),
    ["deposit r0 00000008"],
    {"R0": 8},
    1
)

run_case(
    "SBITIW full-width register destination",
    immediate(2, True, 24, 1),
    ["deposit r1 00001234"],
    {"R1": 0x01001234},
    0
)

run_case(
    "SBITID high register bit",
    immediate(4, True, 31, 2),
    ["deposit r2 00000000"],
    {"R2": 0x80000000},
    0
)

run_case(
    "CBITIB clears a set bit",
    immediate(1, False, 3, 0),
    ["deposit r0 FFFFFFFF"],
    {"R0": 0xFFFFFFF7},
    1
)

run_case(
    "CBITIB reports an already-clear bit",
    immediate(1, False, 3, 0),
    ["deposit r0 00000000"],
    {"R0": 0},
    0
)

run_case(
    "CBITIW full-width register destination",
    immediate(2, False, 24, 1),
    ["deposit r1 FFFFFFFF"],
    {"R1": 0xFEFFFFFF},
    1
)

run_case(
    "CBITID high register bit",
    immediate(4, False, 31, 2),
    ["deposit r2 FFFFFFFF"],
    {"R2": 0x7FFFFFFF},
    1
)

run_case(
    "SBITIB memory destination and boundaries",
    immediate(1, True, 10, 8, b"\x00"),
    [
        "deposit r0 2000",
        "deposit 2000 AA",
        "deposit 2001 00",
        "deposit 2002 BB",
    ],
    {
        "R0": 0x2000,
        "2000": 0xAA,
        "2001": 0x04,
        "2002": 0xBB,
    },
    0
)

run_case(
    "CBITIB negative memory bit offset",
    immediate(1, False, -1, 8, b"\x00"),
    [
        "deposit r0 2000",
        "deposit 1FFE AA",
        "deposit 1FFF FF",
        "deposit 2000 BB",
    ],
    {
        "1FFE": 0xAA,
        "1FFF": 0x7F,
        "2000": 0xBB,
    },
    1
)

run_case(
    "SBITIW negative memory bit offset",
    immediate(2, True, -9, 8, b"\x00"),
    [
        "deposit r0 2000",
        "deposit 1FFE 00",
        "deposit 1FFF AA",
        "deposit 2000 BB",
    ],
    {
        "1FFE": 0x80,
        "1FFF": 0xAA,
        "2000": 0xBB,
    },
    0
)

run_case(
    "SBITID extended memory bit offset",
    immediate(4, True, 257, 8, b"\x00"),
    [
        "deposit r0 2000",
        "deposit 201F AA",
        "deposit 2020 00",
        "deposit 2021 BB",
    ],
    {
        "201F": 0xAA,
        "2020": 0x02,
        "2021": 0xBB,
    },
    0
)

run_case(
    "Interlocked semaphore acquisition",
    immediate(1, True, 0, 8, b"\x00") +
    immediate(1, True, 0, 8, b"\x00"),
    [
        "deposit r0 2000",
        "deposit 2000 00",
    ],
    {"2000": 1},
    1,
    steps=2
)

run_case(
    "Interlocked semaphore release",
    immediate(1, True, 0, 8, b"\x00") +
    immediate(1, False, 0, 8, b"\x00"),
    [
        "deposit r0 2000",
        "deposit 2000 00",
    ],
    {"2000": 0},
    1,
    steps=2
)

print("ALL INTERLOCKED BIT TESTS PASSED")
