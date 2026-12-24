#!/usr/bin/env python3
"""NS32016 Format 3 indirect JUMP regression tests."""

import os
import re
import subprocess


def run(opcode, displacement, compatibility, expected_pc, supported=True):
    env = os.environ.copy()
    env.pop("S375_TEST_ADDR_SIZE", None)

    if compatibility:
        env["S375_TEST_ADDR_SIZE"] = "1"

    commands = [
        f"deposit 1000 {opcode:02X}",
        "deposit 1001 52",
        f"deposit 1002 {displacement:02X}",
        "deposit 2000 A2",
        "deposit 2010 A2",
        "deposit r2 2000",
        "deposit sp0 9000",
        "deposit sp1 8000",
        "deposit psr 0041",
        "deposit pc 1000",
        "step 1",
        "examine pc,psr,sp0,sp1,r2",
        "exit",
        ""
    ]

    output = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        env=env,
        timeout=30,
        check=True
    ).stdout

    if supported:
        assert "Step expired" in output, output
    else:
        assert "Instruction or CPU feature not implemented" in output, output

    expected = {
        "PC": expected_pc,
        "PSR": 0x41,
        "SP0": 0x9000,
        "SP1": 0x8000,
        "R2": 0x2000,
    }

    for register, value in expected.items():
        match = re.search(
            r"\b" + register + r":\t([0-9A-Fa-f]+)", output
        )
        assert match and int(match.group(1), 16) == value, output


run(0x7F, 0, False, 0x2000)
print("Canonical indirect JUMP: PASS")

run(0x7F, 0x10, False, 0x2010)
print("JUMP with register-relative displacement: PASS")

run(0x7C, 0, True, 0x2000)
print("Original Symmetric compiler JUMP encoding: PASS")

run(0x7C, 0, False, 0x1000, supported=False)
print("Legacy encoding rejected without compatibility mode: PASS")

print("ALL JUMP TESTS PASSED")
