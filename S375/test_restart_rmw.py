#!/usr/bin/env python3
"""NS32016 read-modify-write restartability regression."""

import os
import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PC = 0x1000
SP = 0x9000
ABORT = 0x5000
TRACE = 0x5100

PTB = 0x4000
TABLE = 0xC000

# A doubleword crossing a 512-byte virtual page boundary.
TARGET = 0x61FE
BOUNDARY = 0x6200

# Deliberately use nonidentity physical data mappings.
LOW_PHYS = 0xA000
HIGH_PHYS = 0xA200

ORIGINAL = 0x12340010
EXPECTED = ORIGINAL + 1

RW = 0x07
RO = 0x01

failures = []


def run_case(name, low_flags, high_flags, fault_va,
             traced=False, program_hex="43 02 00",
             expected=EXPECTED, target=TARGET,
             original=ORIGINAL, width=4):

    commands = []

    def deposit(address, value, width):
        for i in range(width):
            commands.append(
                f"deposit {address+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def register(name, value):
        commands.append(f"deposit {name} {value:X}")

    def pte(virtual, physical, flags):
        address = TABLE + ((virtual >> 9) * 4)
        deposit(address, physical | flags, 4)

    def examine(name):
        commands.append(f"examine {name}")

    # Instruction under test.
    program = bytes.fromhex(program_hex)

    for i, value in enumerate(program):
        deposit(PC+i, value, 1)

    # First-level page-table entry.
    deposit(PTB, TABLE | RW, 4)

    # Identity-map code, exception handlers, module table
    # and supervisor exception stack.
    for page in (
        0x1000,
        0x2000,
        0x2200,
        0x3000,
        0x5000,
        0x8E00,
    ):
        pte(page, page, RW)

    # Original module.
    deposit(0x2000, 0x123456, 4)

    # Abort/trace handler module.
    deposit(0x2200, 0xABCDEF, 4)
    deposit(0x2208, ABORT, 4)

    # Architectural vectors 2 and 9.
    deposit(0x3000 + 2*4, 0x00002200, 4)
    deposit(0x3000 + 9*4, 0x01002200, 4)

    # RETT 0.
    deposit(ABORT, 0x42, 1)
    deposit(ABORT+1, 0, 1)

    # Same instruction at trace handler.
    deposit(TRACE, 0x42, 1)
    deposit(TRACE+1, 0, 1)

    # Map each byte of the destination independently.
    addresses = []

    for i in range(width):
        va = target + i

        if va < BOUNDARY:
            pa = LOW_PHYS + (va - 0x6000)
        else:
            pa = HIGH_PHYS + (va - BOUNDARY)

        deposit(pa, (original >> (8 * i)) & 255, 1)
        addresses.append(f"{pa:X}")

    pte(0x6000, LOW_PHYS, low_flags)
    pte(0x6200, HIGH_PHYS, high_flags)

    initial_psr = 0x0042 if traced else 0x0040

    for reg, value in {
        "bootmap": 0,
        "cfg": 4,
        "ptb0": PTB,
        "msr": 0x00020000,
        "intbase": 0x3000,
        "mod": 0x2000,
        "sb": 0x123456,
        "pc": PC,
        "psr": initial_psr,
        "sp0": SP,
        "r0": 1,
        "r1": target,
        "r2": 0,
    }.items():
        register(reg, value)

    # Attempt the cross-page read-modify-write operation.
    commands.append("step 1")

    for reg in ("pc", "psr", "sp0", "r0", "r1", "eia"):
        examine(reg)

    for address in addresses:
        examine(address)
    examine("8FF8-8FFF")

    # Resolve the page protection/residency fault.
    pte(0x6000, LOW_PHYS, RW)
    pte(0x6200, HIGH_PHYS, RW)

    # Resume the original instruction.
    commands.append("step 1")
    examine("pc")
    examine("psr")
    examine("sp0")

    commands.append("step 1")
    examine("pc")
    examine("psr")
    examine("r0")
    examine("r1")
    for address in addresses:
        examine(address)

    if traced:
        commands.append("step 1")
        examine("pc")
        examine("psr")
        examine("8FF8-8FFF")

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

    def values(reg):
        return [
            int(v, 16)
            for v in re.findall(
                rf"(?m)^(?:sim>[ \t]*)*"
                rf"{reg.upper()}:[ \t]*([0-9A-Fa-f]+)",
                output
            )
        ]

    assert values("pc") == (
        [ABORT, PC, PC+len(program), TRACE]
        if traced else [ABORT, PC, PC+len(program)]
    ), output

    assert values("eia") == [fault_va], output
    assert values("sp0") == [SP-8, SP], output
    assert values("r0") == [1, 1], output
    assert values("r1") == [target, target], output

    # Inspect the physical bytes before repair and after retry.

    before = int.from_bytes(
        bytes(values(addr)[0] for addr in addresses),
        "little"
    )

    after = int.from_bytes(
        bytes(values(addr)[1] for addr in addresses),
        "little"
    )

    print(f"\n=== {name} ===")
    print(f"Original operand:       {original:0{width*2}X}")
    print(f"Operand after abort:    {before:0{width*2}X}")
    print(f"Operand after retry:    {after:0{width*2}X}")
    print(f"Expected final operand: {expected:0{width*2}X}")

    if before != original:
        failures.append(name + ": partial RMW write before abort")
        print("RMW operand preservation: FAIL")
    else:
        print("RMW operand preservation: PASS")

    if after != expected:
        failures.append(name + ": incorrect result after retry")
        print("Instruction retry: FAIL")
    else:
        print("Instruction retry: PASS")

    # Verify the original fault PC and saved PSR.
    frame_pc = int.from_bytes(
        bytes(values(f"{SP-8+i:X}")[0] for i in range(4)),
        "little"
    )

    frame_psr = int.from_bytes(
        bytes(values(f"{SP-2+i:X}")[0] for i in range(2)),
        "little"
    )

    assert frame_pc == PC, output
    assert frame_psr == initial_psr, output

    print("Faulting PC and PSR preservation: PASS")

    if traced:
        trace_psr = int.from_bytes(
            bytes(values(f"{SP-2+i:X}")[1] for i in range(2)),
            "little"
        )

        trace_pc = int.from_bytes(
            bytes(values(f"{SP-8+i:X}")[1] for i in range(4)),
            "little"
        )

        assert trace_psr == initial_psr, output
        assert trace_pc == PC+len(program), output

        print("Deferred trace after successful retry: PASS")


run_case(
    "First page write-protected",
    RO, RW, TARGET
)

run_case(
    "Second page not resident",
    RW, 0, BOUNDARY
)

run_case(
    "Second page write-protected",
    RW, RO, BOUNDARY
)

run_case(
    "Traced instruction, second page not resident",
    RW, 0, BOUNDARY, traced=True
)


# Extended arithmetic RMW restartability.

extended_cases = [
    ("ROTD",  "4E 43 02 00", 0x24680020),
    ("ASHD",  "4E 47 02 00", 0x24680020),
    ("LSHD",  "4E 57 02 00", 0x24680020),

    ("ADDPD", "4E 7F 02 00", 0x12340011),
    ("SUBPD", "4E 6F 02 00", 0x12340009),

    ("MULD",
     "CE 63 A2 00 00 00 03 00",
     (ORIGINAL * 3) & 0xffffffff),

    ("QUOD",
     "CE 73 A2 00 00 00 03 00",
     ORIGINAL // 3),

    ("REMD",
     "CE 77 A2 00 00 00 03 00",
     ORIGINAL % 3),

    ("MODD",
     "CE 7B A2 00 00 00 03 00",
     ORIGINAL % 3),

    ("DIVD",
     "CE 7F A2 00 00 00 03 00",
     ORIGINAL // 3),
]

for mnemonic, program, result in extended_cases:
    run_case(
        mnemonic + ": first page write-protected",
        RO, RW, TARGET,
        program_hex=program,
        expected=result
    )

    run_case(
        mnemonic + ": second page not resident",
        RW, 0, BOUNDARY,
        program_hex=program,
        expected=result
    )

    run_case(
        mnemonic + ": second page write-protected",
        RW, RO, BOUNDARY,
        program_hex=program,
        expected=result
    )

    run_case(
        mnemonic + ": traced instruction, page not resident",
        RW, 0, BOUNDARY,
        traced=True,
        program_hex=program,
        expected=result
    )


# Bit-field insertion modifies a doubleword crossing a page.

bitfield_cases = [
    ("INSSD", "CE 4B 02 00 07", 0x12340001),
    ("INSD",  "AE 53 02 00 08", 0x12340001),
]

for mnemonic, program, result in bitfield_cases:
    run_case(
        mnemonic + ": first page write-protected",
        RO, RW, TARGET,
        program_hex=program,
        expected=result
    )

    run_case(
        mnemonic + ": second page not resident",
        RW, 0, BOUNDARY,
        program_hex=program,
        expected=result
    )

    run_case(
        mnemonic + ": second page write-protected",
        RW, RO, BOUNDARY,
        program_hex=program,
        expected=result
    )

    run_case(
        mnemonic + ": traced instruction, page not resident",
        RW, 0, BOUNDARY,
        traced=True,
        program_hex=program,
        expected=result
    )

# FFS modifies a single byte containing the search offset.
# Search for bit 20 in immediate source 0x00100000.

run_case(
    "FFSD: first page write-protected",
    RO, RW, TARGET,
    program_hex="6E 47 A2 00 10 00 00 00",
    expected=0x12340014
)

run_case(
    "FFSD: second page write-protected",
    RW, RO, BOUNDARY + 1,
    program_hex="6E 47 A2 00 10 00 00 03",
    expected=0x14340010
)

run_case(
    "FFSD: second page not resident",
    RW, 0, BOUNDARY + 1,
    program_hex="6E 47 A2 00 10 00 00 03",
    expected=0x14340010
)

# SBIT modifies bit 1 in the selected memory byte.

run_case(
    "SBITD: first page write-protected",
    RO, RW, TARGET,
    program_hex="4E 5B 02 00",
    expected=0x12340012
)

run_case(
    "SBITD: second page write-protected",
    RW, RO, BOUNDARY,
    program_hex="4E 5B 02 02",
    expected=0x12360010
)

run_case(
    "SBITD: second page not resident",
    RW, 0, BOUNDARY,
    program_hex="4E 5B 02 02",
    expected=0x12360010
)


# Extended-width multiplication and division.
#
# The boundary separates the low and high destination
# halves, exercising faults in the complete result area.

for size, suffix in ((1, "B"), (2, "W"), (4, "D")):
    bits = size * 8
    mask = (1 << bits) - 1
    target = BOUNDARY - size

    for operation, mnemonic in ((9, "MEI"), (11, "DEI")):
        word = (
            (0x14 << 11)
            | (9 << 6)
            | (operation << 2)
            | (size - 1)
        )

        program = (
            bytes([0xCE, word & 255, word >> 8])
            + mask.to_bytes(size, "big")
            + bytes([0])
        ).hex()

        if operation == 9:
            # Low half is the multiplicand.
            # Upper half deliberately contains unrelated data.
            original = (mask << bits) | mask
            expected = mask * mask
        else:
            quotient = mask - 1
            remainder = mask - 2

            original = quotient * mask + remainder
            expected = (quotient << bits) | remainder

        options = {
            "program_hex": program,
            "expected": expected,
            "original": original,
            "target": target,
            "width": size * 2,
        }

        name = mnemonic + suffix

        run_case(
            name + ": first page write-protected",
            RO, RW, target, **options
        )

        run_case(
            name + ": second page not resident",
            RW, 0, BOUNDARY, **options
        )

        run_case(
            name + ": second page write-protected",
            RW, RO, BOUNDARY, **options
        )

        run_case(
            name + ": traced instruction, page not resident",
            RW, 0, BOUNDARY, traced=True, **options
        )

print("\n=== Restartability summary ===")

if failures:
    for failure in failures:
        print("FAIL:", failure)

    raise SystemExit(1)

print("ALL RMW RESTARTABILITY TESTS PASSED")
