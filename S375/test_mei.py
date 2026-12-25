#!/usr/bin/env python3
"""NS32016 extended unsigned multiplication tests."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"


def opcode(size, src, dst, extensions=b""):
    size_code = {1: 0, 2: 1, 4: 3}[size]

    word = (
        (src << 11) |
        (dst << 6) |
        (9 << 2) |
        size_code
    )

    return bytes([
        0xCE,
        word & 0xFF,
        word >> 8,
    ]) + extensions


def memory(addr, data):
    return [
        f"deposit {addr+i:X} {b:02X}"
        for i, b in enumerate(data)
    ]


def run_case(name, program, setup, expected):
    expected = dict(expected)
    expected["PC"] = 0x1000 + len(program)
    expected["PSR"] = 0xE5

    commands = [
        "deposit pc 1000",
        "deposit psr E5",
    ]

    commands += memory(0x1000, program)
    commands += setup
    commands += ["step 1"]
    commands += [f"examine {reg}" for reg in expected]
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


# MEIB immediate, R4
run_case(
    "MEIB unsigned product and partial registers",
    opcode(1, 0x14, 4, bytes([0xFF])),
    [
        "deposit r4 AABBCCFF",
        "deposit r5 11223300",
    ],
    {
        "R4": 0xAABBCC01,
        "R5": 0x112233FE,
    }
)

# MEIW immediate, R4
run_case(
    "MEIW full 32-bit product",
    opcode(2, 0x14, 4, bytes.fromhex("FFFF")),
    [
        "deposit r4 AABBFFFF",
        "deposit r5 CCDD0000",
    ],
    {
        "R4": 0xAABB0001,
        "R5": 0xCCDDFFFE,
    }
)

# MEID immediate, R4
run_case(
    "MEID full 64-bit product",
    opcode(4, 0x14, 4, bytes.fromhex("FFFFFFFF")),
    [
        "deposit r4 FFFFFFFF",
        "deposit r5 00000000",
    ],
    {
        "R4": 0x00000001,
        "R5": 0xFFFFFFFE,
    }
)

run_case(
    "MEID zero multiplication",
    opcode(4, 0x14, 4, bytes(4)),
    [
        "deposit r4 FFFFFFFF",
        "deposit r5 FFFFFFFF",
    ],
    {
        "R4": 0,
        "R5": 0,
    }
)

run_case(
    "MEID register source",
    opcode(4, 0, 6),
    [
        "deposit r0 10000",
        "deposit r6 10000",
        "deposit r7 FFFFFFFF",
    ],
    {
        "R0": 0x10000,
        "R6": 0,
        "R7": 1,
    }
)

run_case(
    "MEID overlapping source and destination",
    opcode(4, 4, 4),
    [
        "deposit r4 10000",
        "deposit r5 FFFFFFFF",
    ],
    {
        "R4": 0,
        "R5": 1,
    }
)

# Test memory destinations at all three widths.
for size in (1, 2, 4):
    maximum = (1 << (size * 8)) - 1
    product = maximum * maximum

    src = maximum.to_bytes(size, "little")

    old = (
        maximum.to_bytes(size, "little")
        + bytes([0xA5] * size)
        + b"\x5A"
    )

    new = product.to_bytes(size * 2, "little") + b"\x5A"

    setup = [
        "deposit r0 2000",
        "deposit r1 3000",
    ]

    setup += memory(0x2000, src)
    setup += memory(0x2FFF, b"\x55")
    setup += memory(0x3000, old)

    expected = {
        "R0": 0x2000,
        "R1": 0x3000,
        "2FFF": 0x55,
    }

    expected.update({
        f"{0x3000+i:X}": b
        for i, b in enumerate(new)
    })

    expected.update({
        f"{0x2000+i:X}": b
        for i, b in enumerate(src)
    })

    run_case(
        f"MEI {size * 8}-bit memory destination",
        opcode(size, 8, 9, b"\x00\x00"),
        setup,
        expected,
    )


# Both operands use TOS.
# First operand is popped, but the extended destination
# occupies its original preallocated stack space.
run_case(
    "MEID stack source and extended destination",
    opcode(4, 0x17, 0x17),
    ["deposit sp0 4000"] + memory(
        0x4000,
        bytes.fromhex(
            "FFFFFFFF FFFFFFFF AAAAAAAA 55"
        ),
    ),
    {
        "SP0": 0x4004,
        "4004": 1,
        "4005": 0,
        "4006": 0,
        "4007": 0,
        "4008": 0xFE,
        "4009": 0xFF,
        "400A": 0xFF,
        "400B": 0xFF,
        "400C": 0x55,
    }
)

print("ALL MEI INSTRUCTION TESTS PASSED")
