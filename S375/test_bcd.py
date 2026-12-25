#!/usr/bin/env python3
"""NS32016 packed decimal arithmetic regression tests."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"


def opcode(size, subtract, src, dst, extensions=b""):
    size_code = {1: 0, 2: 1, 4: 3}[size]
    operation = 11 if subtract else 15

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


def bcd(value):
    return int(str(value), 16)


def immediate(size, subtract, value, reg):
    return opcode(
        size, subtract, 0x14, reg,
        bcd(value).to_bytes(size, "big")
    )


def run_case(name, program, setup, expected,
             carry_in=0, carry_out=0, steps=1):

    expected = dict(expected)
    expected["PC"] = 0x1000 + len(program)
    expected["PSR"] = 0xC4 | carry_out

    commands = [
        "deposit pc 1000",
        f"deposit psr {0xE4 | carry_in:X}",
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


def arithmetic_case(name, size, subtract,
                    src, dst, carry_in=0):

    modulus = 10 ** (size * 2)
    mask = (1 << (size * 8)) - 1
    upper = 0xA5A5A5A5 & ~mask

    if subtract:
        value = dst - src - carry_in
        carry_out = int(value < 0)
    else:
        value = dst + src + carry_in
        carry_out = int(value >= modulus)

    expected = upper | bcd(value % modulus)

    run_case(
        name,
        immediate(size, subtract, src, 0),
        [f"deposit r0 {upper | bcd(dst):X}"],
        {"R0": expected},
        carry_in=carry_in,
        carry_out=carry_out,
    )


arithmetic_case("ADDPB basic addition",
                1, False, 12, 34)

arithmetic_case("ADDPB incoming carry",
                1, False, 10, 78, 1)

arithmetic_case("ADDPB decimal overflow",
                1, False, 1, 99)

arithmetic_case("ADDPW digit carry propagation",
                2, False, 1, 999)

arithmetic_case("ADDPW decimal overflow",
                2, False, 6399, 5432)

arithmetic_case("ADDPD eight-digit addition",
                4, False, 87858320, 12305678, 1)

arithmetic_case("ADDPD maximum decimal overflow",
                4, False, 99999999, 99999999, 1)

arithmetic_case("SUBPB basic subtraction",
                1, True, 22, 88)

arithmetic_case("SUBPB incoming borrow",
                1, True, 22, 88, 1)

arithmetic_case("SUBPB decimal underflow",
                1, True, 1, 0)

arithmetic_case("SUBPW borrow propagation",
                2, True, 1, 1000)

arithmetic_case("SUBPW decimal underflow",
                2, True, 5678, 1234)

arithmetic_case("SUBPD eight-digit subtraction",
                4, True, 12345678, 87654321)

arithmetic_case("SUBPD maximum borrow",
                4, True, 99999999, 0, 1)

# Memory destination, with surrounding bytes preserved.
run_case(
    "ADDPW memory destination",
    opcode(2, False, 0x14, 8,
           bytes.fromhex("8766 00")),
    [
        "deposit r0 2000",
        "deposit 1FFF AA",
        "deposit 2000 34",
        "deposit 2001 12",
        "deposit 2002 BB",
    ],
    {
        "R0": 0x2000,
        "1FFF": 0xAA,
        "2000": 0,
        "2001": 0,
        "2002": 0xBB,
    },
    carry_out=1
)

run_case(
    "ADDPB stack source and destination",
    opcode(1, False, 0x17, 0x17),
    [
        "deposit sp0 4000",
        "deposit 4000 08",
        "deposit 4001 91",
        "deposit 4002 55",
    ],
    {
        "SP0": 0x4001,
        "4001": 0,
        "4002": 0x55,
    },
    carry_in=1,
    carry_out=1
)

run_case(
    "ADDPD chained sixteen-digit addition",
    immediate(4, False, 1, 0) +
    immediate(4, False, 0, 1),
    [
        "deposit r0 99999999",
        "deposit r1 12345678",
    ],
    {
        "R0": 0,
        "R1": 0x12345679,
    },
    steps=2
)

run_case(
    "SUBPD chained sixteen-digit subtraction",
    immediate(4, True, 1, 0) +
    immediate(4, True, 0, 1),
    [
        "deposit r0 00000000",
        "deposit r1 12345678",
    ],
    {
        "R0": 0x99999999,
        "R1": 0x12345677,
    },
    steps=2
)

print("ALL PACKED DECIMAL TESTS PASSED")
