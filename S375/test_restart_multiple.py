#!/usr/bin/env python3

import os
import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PC = 0x1000
ABORT = 0x5000
TRACE = 0x5100
SP = 0x9000
PTB = 0x4000
TABLE = 0xC000
INTBASE = 0x3000

PSR_P = 0x0400
PSR_T = 0x0002
PSR_Z = 0x0040
PSR_N = 0x0080
PSR_L = 0x0004

PAGES = {
    0x0000: 0x0000,
    0x0200: 0x0200,
    0x1000: 0x1000,
    0x3000: 0x3000,
    0x5000: 0x5000,
    0x6000: 0xA000,
    0x6200: 0xA200,
    0x7000: 0xB000,
    0x7200: 0xB200,
    0x8E00: 0x8E00,
}


def physical(va):
    return PAGES[va & ~0x1FF] + (va & 0x1FF)


def run_case(name, size, compare=False,
             fault="source", protection=False,
             trace=False, mismatch=False,
             early=False, unaligned=False):

    commands = []

    def deposit(address, value, width=1):
        for i in range(width):
            commands.append(
                f"deposit {address+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def reg(name, value):
        commands.append(f"deposit {name} {value:X}")

    def examine(name):
        commands.append(f"examine {name}")

    def setpage(va, flags):
        pte = TABLE + ((va & 0xFE00) >> 7)
        deposit(pte, PAGES[va] | flags, 4)

    def putblock(va, data):
        for i, byte in enumerate(data):
            deposit(physical(va+i), byte)

    def examine_block(va):
        for i in range(16):
            examine(f"{physical(va+i):X}")

    src = 0x61FF if unaligned else 0x61F8
    dst = 0x71FF if unaligned else 0x71F8

    original_psr = 0x21 | (PSR_T if trace else 0)

    source = bytes(range(0x10, 0x20))

    if compare:
        destination = source
    else:
        destination = bytes([0xA5] * 16)

    if early:
        source = bytes([0x30]) + source[1:]

    # Register-relative operands: 0(R0), 0(R1).
    # Canonical length encoding: (count - 1) * size.
    operation = 1 if compare else 0
    word = (
        (8 << 11)
        | (9 << 6)
        | (operation << 2)
        | (size - 1)
    )

    program = bytes([
        0xCE,
        word & 255,
        word >> 8,
        0,
        0,
        16 - size
    ])

    reg("bootmap", 0)
    reg("cfg", 4)

    # First-level table for the first 64 KB.
    deposit(PTB, TABLE | 7, 4)

    for va in PAGES:
        setpage(va, 7)

    badpage = 0x6200 if fault == "source" else 0x7200

    setpage(badpage, 1 if protection else 0)

    # Module descriptors and exception vectors.
    deposit(0x100, 0x123456, 4)
    deposit(0x200, 0xABCDEF, 4)
    deposit(0x208, ABORT, 4)

    deposit(INTBASE + 2*4, 0x00000200, 4)
    deposit(INTBASE + 9*4, 0x01000200, 4)

    # RETT 0.
    deposit(ABORT, 0x42)
    deposit(ABORT + 1, 0)
    deposit(TRACE, 0x42)
    deposit(TRACE + 1, 0)

    for i, byte in enumerate(program):
        deposit(PC+i, byte)

    putblock(src, source)
    putblock(dst, destination)

    reg("ptb0", PTB)
    reg("msr", 0x20000)
    reg("intbase", INTBASE)
    reg("sp0", SP)
    reg("mod", 0x100)
    reg("sb", 0x123456)
    reg("r0", src)
    reg("r1", dst)
    reg("r2", 0x11223344)
    reg("psr", original_psr)
    reg("pc", PC)

    commands.append("step 1")

    examine("pc")
    examine("psr")
    examine("r0")
    examine("r1")
    examine("r2")
    examine("sp0")

    if not early:
        examine("eia")

        for address in range(SP-8, SP):
            examine(f"{address:X}")

        examine_block(dst)

        # Resolve the fault.
        setpage(badpage, 7)

        # Change an already-compared source element to prove
        # CMPM restarts from the beginning of the instruction.
        if mismatch:
            deposit(physical(src), 0x30)

        commands.append("step 1")
        examine("pc")
        examine("sp0")

        commands.append("step 1")
        examine("pc")
        examine("psr")
        examine("r0")
        examine("r1")
        examine("r2")

        examine_block(dst)

        if trace:
            commands.append("step 1")
            examine("pc")

    else:
        examine_block(dst)

    commands.append("quit")

    env = os.environ.copy()
    env["S375_QUIET"] = "1"
    env["S375_TEST_CLOCK_STEPS"] = "1"

    result = subprocess.run(
        [str(SIM)],
        input="\n".join(commands) + "\n",
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        env=env,
        timeout=30
    )

    output = result.stdout

    def values(name):
        pattern = (
            r"(?im)^(?:sim>[ \t]*)*[ \t]*"
            + re.escape(str(name))
            + r":[ \t]*([0-9a-f]+)"
        )

        return [
            int(value, 16)
            for value in re.findall(pattern, output)
        ]

    def check(label, actual, expected):
        if actual != expected:
            print(output)
            raise AssertionError(
                f"{name}: {label}: "
                f"expected {expected!r}, got {actual!r}"
            )

    def block(snapshot):
        return bytes(
            values(f"{physical(dst+i):X}")[snapshot]
            for i in range(16)
        )

    check("simulator exit", result.returncode, 0)

    if early:
        check("PC", values("pc"), [PC+len(program)])
        check("stack pointer", values("sp0"), [SP])
        check("early comparison flags",
              values("psr"),
              [original_psr | PSR_N | PSR_L])
        check("destination unchanged", block(0), destination)

    else:
        expected_pc = [ABORT, PC, PC+len(program)]

        if trace:
            expected_pc.append(TRACE)

        check("PC", values("pc"), expected_pc)
        check("EIA", values("eia"), [badpage])
        check("stack pointer", values("sp0"), [SP-8, SP])

        frame = bytes(
            values(f"{address:X}")[0]
            for address in range(SP-8, SP)
        )

        check("saved PC", int.from_bytes(frame[:4], "little"), PC)
        check("saved MOD", int.from_bytes(frame[4:6], "little"),
              0x100)
        check("saved PSR", int.from_bytes(frame[6:], "little"),
              original_psr)

        check("destination preserved on abort",
              block(0), destination)

        check("source register", values("r0"), [src, src])
        check("destination register", values("r1"), [dst, dst])
        check("unrelated register", values("r2"),
              [0x11223344, 0x11223344])

        if compare:
            check("comparison leaves memory unchanged",
                  block(1), destination)

            flags = (PSR_N | PSR_L) if mismatch else PSR_Z
        else:
            check("complete destination after retry",
                  block(1), source)

            flags = 0

        expected_psr = original_psr | flags

        if trace:
            expected_psr |= PSR_P

        check("final PSR", values("psr")[-1], expected_psr)

    print(f"{name}: PASS")


total = 0

for size, suffix in [(1, "B"), (2, "W"), (4, "D")]:

    run_case(
        f"MOVM{suffix} source page not resident",
        size,
        fault="source"
    )
    total += 1

    run_case(
        f"MOVM{suffix} destination page not resident",
        size,
        fault="destination"
    )
    total += 1

    run_case(
        f"MOVM{suffix} cross-page destination protection",
        size,
        fault="destination",
        protection=True,
        unaligned=True
    )
    total += 1

    run_case(
        f"CMPM{suffix} source page not resident",
        size,
        compare=True,
        fault="source"
    )
    total += 1

    run_case(
        f"CMPM{suffix} destination page not resident",
        size,
        compare=True,
        fault="destination"
    )
    total += 1

    run_case(
        f"CMPM{suffix} restart from first element",
        size,
        compare=True,
        fault="source",
        mismatch=True
    )
    total += 1

    run_case(
        f"CMPM{suffix} mismatch avoids later page fault",
        size,
        compare=True,
        fault="source",
        early=True
    )
    total += 1

run_case(
    "MOVMD deferred trace after retry",
    4,
    fault="destination",
    protection=True,
    trace=True,
    unaligned=True
)

total += 1

print()
print(f"Scenarios passed: {total}")
print("ALL MULTIPLE-TRANSFER RESTARTABILITY TESTS PASSED")
