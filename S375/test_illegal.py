#!/usr/bin/env python3
"""NS32016 privileged-instruction exception regression."""

import os
import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PC = 0x1000
ILL = 0x5030
UND = 0x5060
SP0 = 0x9000
SP1 = 0xA000

USER_PSR = 0x0BE5


def format2(operation, quick, size, gen=2):
    word = (
        (gen << 11)
        | (quick << 7)
        | (operation << 4)
        | 0x0C
        | (size - 1)
    )
    return word.to_bytes(2, "little")


def extended(prefix, word):
    return bytes([prefix]) + word.to_bytes(2, "little")


def mmu(operation, reg, gen=2):
    return extended(
        0x1E,
        (gen << 11) | (reg << 7) |
        (operation << 2) | 3
    )


def validate(operation):
    return extended(
        0x1E,
        (2 << 11) | (operation << 2) | 2
    )


def transfer(reg, size):
    # Memory operands: 0(R0), 0(R1).
    word = (
        (8 << 11) | (9 << 6) |
        (reg << 3) | 4 | (size - 1)
    )
    return extended(0xAE, word) + bytes([0, 0])


def run_case(name, program, vector=4, cfg=4,
             psr=USER_PSR, expected=None):

    commands = []

    def deposit(address, value, width):
        for i in range(width):
            commands.append(
                f"deposit {address+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def register(name, value):
        commands.append(f"deposit {name} {value:X}")

    for i, value in enumerate(program):
        deposit(PC + i, value, 1)

    deposit(0x100, 0x123456, 4)

    # ILL and UND vectors have different entry addresses.
    deposit(0x4010, 0x00300200, 4)
    deposit(0x4028, 0x00600200, 4)
    deposit(0x200, 0xABCDEF, 4)
    deposit(0x208, 0x5000, 4)

    # RETT 0 from either handler.
    deposit(ILL, 0x42, 1)
    deposit(ILL + 1, 0, 1)
    deposit(UND, 0x42, 1)
    deposit(UND + 1, 0, 1)

    # Canary operands: unauthorized accesses must not modify them.
    deposit(0x6000, 0x12345678, 4)
    deposit(0x6100, 0xDEADBEEF, 4)
    deposit(SP1, 0xAABBCCDD, 4)

    initial = {
        "bootmap": 0,
        "cfg": cfg,
        "msr": 0,
        "intbase": 0x4000,
        "mod": 0x100,
        "sb": 0x123456,
        "sp0": SP0,
        "sp1": SP1,
        "psr": psr,
        "r0": 0x6000,
        "r1": 0x6100,
        "r2": 0xA5A50020,
        "r3": 0x12345678,
        "pc": PC,
    }

    for reg, value in initial.items():
        register(reg, value)

    observed = (
        "pc", "psr", "mod", "sb", "sp0", "sp1",
        "cfg", "intbase", "r0", "r1", "r2", "r3"
    )

    commands.append("step 1")

    for reg in observed:
        commands.append(f"examine {reg}")

    # Verify memory and both stack boundaries.
    commands.extend([
        "examine 6000-6003",
        "examine 6100-6103",
        "examine A000-A003",
    ])

    if vector:
        commands.append("examine 8FF8-8FFF")

        # Skip the rejected instruction, then return.
        deposit(SP0 - 8, PC + len(program), 4)

        commands.append("step 1")

        for reg in observed:
            commands.append(f"examine {reg}")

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

    def check(reg, values):
        actual = [
            int(x, 16)
            for x in re.findall(
                rf"(?m)^(?:sim>[ \t]*)*"
                rf"{reg.upper()}:[ \t]*([0-9A-Fa-f]+)",
                output
            )
        ]

        assert actual == values, (
            f"{name}: {reg}: "
            f"expected {[hex(x) for x in values]}, "
            f"got {[hex(x) for x in actual]}\n{output}"
        )

    assert "Unsupported instruction" not in output, output
    assert output.count("Step expired") == (2 if vector else 1), output

    if vector:
        trapped = dict(initial)
        trapped.update({
            "pc": ILL if vector == 4 else UND,
            "psr": psr & ~0x0702,
            "mod": 0x200,
            "sb": 0xABCDEF,
            "sp0": SP0 - 8,
        })

        returned = dict(initial)
        returned["pc"] = PC + len(program)

        for reg in observed:
            check(reg, [trapped[reg], returned[reg]])

        frame = (
            PC.to_bytes(4, "little")
            + (0x100).to_bytes(2, "little")
            + psr.to_bytes(2, "little")
        )

        for i, value in enumerate(frame):
            check(f"{SP0-8+i:X}", [value])

    else:
        final = dict(initial)
        final["pc"] = PC + len(program)
        final.update(expected or {})

        for reg in observed:
            check(reg, [final[reg]])

    for address, value in (
        (0x6000, 0x12345678),
        (0x6100, 0xDEADBEEF),
        (SP1, 0xAABBCCDD),
    ):
        for i in range(4):
            check(
                f"{address+i:X}",
                [(value >> (8*i)) & 255]
            )

    print(f"{name}: PASS")


# Exception return instructions.
run_case("User RETT", bytes.fromhex("42 00"))
run_case("User RETI", bytes.fromhex("52"))

# CPU configuration.
run_case("User SETCFG", bytes.fromhex("0E 8B 03"))

# Protected CPU registers.
run_case("User LPRW PSR", format2(6, 13, 2))
run_case("User SPRW PSR", format2(2, 13, 2))
run_case("User LPRD INTBASE", format2(6, 14, 4))
run_case("User SPRD INTBASE", format2(2, 14, 4))

# Verify that TOS is not consumed by rejected instructions.
run_case("User LPRW PSR from TOS", format2(6, 13, 2, 0x17))

# Protected PSR modifications.
run_case("User BISPSRW", format2(7, 6, 2))
run_case("User BICPSRW", format2(7, 2, 2))

# Every implemented MMU register.
for name, reg in (
    ("BPR0", 0),
    ("BPR1", 1),
    ("MSR", 10),
    ("BCNT", 11),
    ("PTB0", 12),
    ("PTB1", 13),
    ("EIA", 15),
):
    run_case("User LMR " + name, mmu(2, reg))
    run_case("User SMR " + name, mmu(3, reg))

run_case("User RDVAL", validate(0))
run_case("User WRVAL", validate(1))

# Supervisor/user transfers, all three operand widths.
for suffix, size in (("B", 1), ("W", 2), ("D", 4)):
    run_case("User MOVSU" + suffix, transfer(1, size))
    run_case("User MOVUS" + suffix, transfer(3, size))

# Distinguish disabled MMU from prohibited access.
run_case(
    "Disabled MMU, user LMR",
    mmu(2, 10), vector=10, cfg=0
)
run_case(
    "Disabled MMU, supervisor SMR",
    mmu(3, 10), vector=10, cfg=0, psr=0x0840
)
run_case(
    "Disabled MMU, user RDVAL",
    validate(0), vector=10, cfg=0
)
run_case(
    "Disabled MMU, user WRVAL",
    validate(1), vector=10, cfg=0
)

# Legal user-mode operations must continue to work.
run_case(
    "Legal user LPRB UPSR",
    format2(6, 0, 1),
    vector=0, expected={"psr": 0x0B20}
)
run_case(
    "Legal user SPRB UPSR",
    format2(2, 0, 1),
    vector=0, expected={"r2": 0xA5A500E5}
)
run_case(
    "Legal user BISPSRB",
    format2(7, 6, 1),
    vector=0
)
run_case(
    "Legal user BICPSRB",
    format2(7, 2, 1),
    vector=0, expected={"psr": 0x0BC5}
)

print("ALL PRIVILEGED INSTRUCTION TESTS PASSED")
