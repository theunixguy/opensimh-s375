#!/usr/bin/env python3
"""NS32016 array bounds checking regression tests."""

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def check(name, size, lower, upper, index,
          expected, flags, same_register=False):

    opcode_size = {1: 0, 2: 1, 4: 3}[size]

    instruction = bytes([
        0xEE,
        opcode_size | (0 if same_register else 8),
        0xA8,
        0x86,
        0x00
    ])

    bounds = (
        upper.to_bytes(size, "little", signed=True) +
        lower.to_bytes(size, "little", signed=True)
    )

    commands = [
        f"deposit {0x1000+i:X} {b:02X}"
        for i, b in enumerate(instruction)
    ]

    commands += [
        f"deposit {0x600+i:X} {b:02X}"
        for i, b in enumerate(bounds)
    ]

    commands += [
        f"deposit r0 {index & 0xFFFFFFFF:08X}",
        "deposit r1 A5A5A5A5",
        "deposit psr 0061",
        "deposit pc 1000",
        "step 1",
        "examine pc",
        "examine r0",
        "examine r1",
        "examine psr",
        "exit",
        ""
    ]

    output = subprocess.run(
        [str(SIM)],
        input="\n".join(commands),
        text=True,
        capture_output=True,
        timeout=10,
        check=True
    ).stdout

    assert "Step expired" in output, output
    assert "PC:\t00001005" in output, output
    assert f"PSR:\t{flags:04X}" in output, output

    if expected is not None:
        register = "R0" if same_register else "R1"
        assert f"{register}:\t{expected:08X}" in output, output

    print(f"{name}: PASS")

check("CHECKD valid signed index",
      4, -3, 6, -1, 2, 0x41)

check("CHECKD lower boundary",
      4, -3, 6, -3, 0, 0x41)

check("CHECKD upper boundary",
      4, -3, 6, 6, 9, 0x41)

check("CHECKD below lower bound",
      4, -3, 6, -4, None, 0x61)

check("CHECKD above upper bound",
      4, -3, 6, 7, None, 0x61)

check("CHECKB signed operands",
      1, -10, 10, -5, 5, 0x41)

check("CHECKW signed operands",
      2, -1000, 1000, -500, 500, 0x41)

check("CHECKD original kernel operand arrangement",
      4, 0, 6, 3, 3, 0x41, True)

print("ALL CHECK TESTS PASSED")
