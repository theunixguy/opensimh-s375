#!/usr/bin/env python3
"""NS32016 architectural integer divide-by-zero regression."""

import os
import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PC = 0x1000
HANDLER = 0x5030
SP0 = 0x9000
SP1 = 0xA000

OPS = {
    "DEI": 11,
    "QUO": 12,
    "REM": 13,
    "MOD": 14,
    "DIV": 15,
}

SIZES = {
    "B": 1,
    "W": 2,
    "D": 4,
}


def run_case(name, operation, size, user, tos=False):
    commands = []

    def deposit(address, value, width):
        for i in range(width):
            commands.append(
                f"deposit {address+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def register(name, value):
        commands.append(f"deposit {name} {value:X}")

    def examine(name):
        commands.append(f"examine {name}")

    mask = (1 << (size * 8)) - 1
    preserved = 0xA5A50000 & ~mask

    # Exercise both flags and preservation of interrupt enable.
    psr = 0x0BE5 if user else 0x00E5

    # R0 or TOS is the divisor; R2 is the destination.
    # DEI uses R2/R3 as the extended destination pair.
    source = 0x17 if tos else 0
    word = (
        (source << 11)
        | (2 << 6)
        | (operation << 2)
        | (size - 1)
    )

    program = bytes([0xCE, word & 255, word >> 8])

    for i, value in enumerate(program):
        deposit(PC + i, value, 1)

    # Original module descriptor.
    deposit(0x100, 0x123456, 4)

    # Vector 6: module 0x200, procedure offset 0x30.
    deposit(0x4000 + 6 * 4, 0x00300200, 4)

    # Exception handler module.
    deposit(0x200, 0xABCDEF, 4)
    deposit(0x208, 0x5000, 4)

    # RETT 0.
    deposit(HANDLER, 0x42, 1)
    deposit(HANDLER + 1, 0, 1)

    register("bootmap", 0)
    register("cfg", 0)
    register("msr", 0)
    register("intbase", 0x4000)
    register("mod", 0x100)
    register("sb", 0x123456)
    register("sp0", SP0)
    register("sp1", SP1)
    register("psr", psr)

    # Nonzero upper register bits for byte/word zero divisors.
    register("r0", preserved)
    register("r2", preserved | 17)
    register("r3", preserved)
    register("pc", PC)

    active_sp = SP1 if user else SP0

    if tos:
        deposit(active_sp, 0, size)

    registers = (
        "pc", "psr", "mod", "sb",
        "sp0", "sp1", "r0", "r2", "r3"
    )

    # Execute the faulting instruction.
    commands.append("step 1")

    for reg in registers:
        examine(reg)

    examine("8FF8-8FFF")

    # Correct the divisor while stopped in the exception handler.
    if tos:
        deposit(active_sp, 5, size)
    else:
        register("r0", preserved | 5)

    # Return to the original instruction.
    commands.append("step 1")

    for reg in registers:
        examine(reg)

    # Retry the division.
    commands.append("step 1")

    for reg in registers:
        examine(reg)

    commands.append("exit")

    env = dict(os.environ)
    env["S375_TEST_CLOCK_STEPS"] = "1"
    env["S375_QUIET"] = "1"

    proc = subprocess.run(
        [str(SIM)],
        input="\n".join(commands) + "\n",
        capture_output=True,
        text=True,
        timeout=15,
        check=True,
        env=env,
    )

    output = proc.stdout + proc.stderr

    def check(reg, expected):
        actual = [
            int(x, 16)
            for x in re.findall(
                rf"(?m)^(?:sim>[ \t]*)*{reg.upper()}:[ \t]*([0-9A-Fa-f]+)",
                output
            )
        ]

        assert actual == expected, (
            f"{name}: {reg}: "
            f"expected {[hex(x) for x in expected]}, "
            f"got {[hex(x) for x in actual]}\n{output}"
        )

    assert output.count("Step expired") == 3, output
    assert "Unsupported instruction" not in output, output

    result = 3 if operation in (12, 15) else 2

    corrected_r0 = preserved if tos else preserved | 5

    final_sp0 = SP0 + (size if tos and not user else 0)
    final_sp1 = SP1 + (size if tos and user else 0)

    # Trap entry, exception return, successful retry.
    check("pc", [HANDLER, PC, PC + len(program)])
    check("psr", [psr & ~0x0710, psr, psr])
    check("mod", [0x200, 0x100, 0x100])
    check("sb", [0xABCDEF, 0x123456, 0x123456])
    check("sp0", [SP0 - 8, SP0, final_sp0])
    check("sp1", [SP1, SP1, final_sp1])

    check("r0", [preserved, corrected_r0, corrected_r0])

    check("r2", [
        preserved | 17,
        preserved | 17,
        preserved | result,
    ])

    check("r3", [
        preserved,
        preserved,
        preserved | (3 if operation == 11 else 0),
    ])

    frame = (
        PC.to_bytes(4, "little")
        + (0x100).to_bytes(2, "little")
        + psr.to_bytes(2, "little")
    )

    for i, value in enumerate(frame):
        check(f"{SP0-8+i:X}", [value])

    mode = "user" if user else "supervisor"
    operand = "TOS" if tos else "register"

    print(f"{name} {mode}, {operand}: PASS")


for mnemonic, operation in OPS.items():
    for suffix, size in SIZES.items():
        for user in (False, True):
            run_case(mnemonic + suffix, operation, size, user)

# Verify restoration of a stack operand consumed before the trap.
for mnemonic, operation in OPS.items():
    for user in (False, True):
        run_case(mnemonic + "D", operation, 4, user, tos=True)

print("ALL DIVIDE-BY-ZERO EXCEPTION TESTS PASSED")
