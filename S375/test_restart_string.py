#!/usr/bin/env python3
"""NS32016 string-element MMU restartability regression."""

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

RW = 7
RO = 1

PAGES = {
    0x1000: 0x1000,
    0x2000: 0x2000,
    0x2200: 0x2200,
    0x3000: 0x3000,
    0x5000: 0x5000,
    0x6000: 0xA000,
    0x6200: 0xA200,
    0x7000: 0xB000,
    0x7200: 0xB200,
    0x8000: 0xD000,
    0x8200: 0xD200,
    0x8E00: 0x8E00,
}


def physical(va):
    return PAGES[va & ~0x1FF] + (va & 0x1FF)


def run_case(name, word, src, dst, elements,
             completed, fault, fault_flags=0,
             translated=None, match=0, traced=False):

    commands = []

    width = (word & 3) + 1
    count = len(elements)

    assert all(len(e) == width for e in elements)

    backward = bool(word & 0x100)
    direction = -width if backward else width

    skip = (word & 0x3C) == 0x0C
    compare = (word & 0x3C) == 4
    move = not (skip or compare)

    result_elements = elements

    if translated is not None:
        result_elements = [
            bytes([n]) for n in translated
        ]

    def deposit(addr, value, size=1):
        for i in range(size):
            commands.append(
                f"deposit {addr+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def register(name, value):
        commands.append(f"deposit {name} {value:X}")

    def examine(name):
        commands.append(f"examine {name}")

    def pte(va, flags):
        deposit(
            TABLE + ((va >> 9) * 4),
            PAGES[va] | flags,
            4
        )

    program = bytes([0x0E, word & 255, word >> 8])

    for i, value in enumerate(program):
        deposit(PC+i, value)

    deposit(PTB, TABLE | RW, 4)

    for page in PAGES:
        pte(page, RW)

    pte(fault & ~0x1FF, fault_flags)

    # Original module and architectural exception vectors.
    deposit(0x2000, 0x123456, 4)
    deposit(0x2200, 0xABCDEF, 4)
    deposit(0x2208, ABORT, 4)

    deposit(0x3008, 0x00002200, 4)
    deposit(0x3024, 0x01002200, 4)

    # RETT 0.
    deposit(ABORT, 0x42)
    deposit(ABORT + 1, 0)
    deposit(TRACE, 0x42)
    deposit(TRACE + 1, 0)

    # Source elements in string iteration order.
    for i, element in enumerate(elements):
        for j, value in enumerate(element):
            deposit(
                physical(src + i*direction + j),
                value
            )

    # Initialize the destination with sentinel bytes,
    # or equal comparison data for CMPS.
    destinations = []
    initial_destination = []

    for i in range(count):
        element = (
            result_elements[i]
            if compare else bytes([0xA5] * width)
        )

        for j, value in enumerate(element):
            addr = physical(dst + i*direction + j)

            deposit(addr, value)
            destinations.append(addr)
            initial_destination.append(value)

    # Translation table straddles a separate page boundary.
    if translated is not None:
        for element, value in zip(elements, translated):
            deposit(
                physical(0x81FE + element[0]),
                value
            )

    initial_psr = 0x42 if traced else 0x40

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
        "r0": count,
        "r1": src,
        "r2": dst,
        "r3": 0x81FE,
        "r4": match,
    }.items():
        register(reg, value)

    # Execute until the MMU abort.
    commands.append("step 1")

    for reg in (
        "pc", "psr", "sp0", "r0",
        "r1", "r2", "r3", "r4", "eia"
    ):
        examine(reg)

    for addr in destinations:
        examine(f"{addr:X}")

    examine("8FF8-8FFF")

    # Repair the faulting page.
    pte(fault & ~0x1FF, RW)

    # Change a previously completed source element.
    # A correctly resumed move must not copy it again.
    if move and completed:
        deposit(
            physical(src),
            elements[0][0] ^ 0x80
        )

    # Return from the abort.
    commands.append("step 1")
    examine("pc")
    examine("sp0")

    # Finish the remaining string elements.
    commands.append("step 1")

    for reg in ("pc", "psr", "r0", "r1",
                "r2", "r3", "r4"):
        examine(reg)

    for addr in destinations:
        examine(f"{addr:X}")

    if traced:
        commands.append("step 1")
        examine("pc")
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

    def check(reg, expected):
        actual = values(reg)

        assert actual == expected, (
            f"{name}: {reg}: "
            f"expected {expected}, got {actual}\n"
            + output
        )

    check(
        "pc",
        [ABORT, PC, PC + 3, TRACE]
        if traced else [ABORT, PC, PC + 3]
    )

    check("eia", [fault])
    check("sp0", [SP-8, SP])

    # Verify preserved progress and final register values.
    check("r0", [count-completed, 0])

    check(
        "r1",
        [src + completed*direction,
         src + count*direction]
    )

    check(
        "r2",
        [dst, dst] if skip else
        [dst + completed*direction,
         dst + count*direction]
    )

    check("r3", [0x81FE, 0x81FE])
    check("r4", [match, match])

    before = bytes(
        values(f"{addr:X}")[0]
        for addr in destinations
    )

    after = bytes(
        values(f"{addr:X}")[1]
        for addr in destinations
    )

    old = bytes(initial_destination)

    if move:
        expected_before = (
            b"".join(result_elements[:completed])
            + old[completed*width:]
        )

        expected_after = b"".join(result_elements)
    else:
        expected_before = old
        expected_after = old

    assert before == expected_before, (
        f"{name}: partial-element preservation failed\n"
        f"Expected: {expected_before.hex()}\n"
        f"Actual:   {before.hex()}\n{output}"
    )

    assert after == expected_after, (
        f"{name}: restarted string result incorrect\n"
        f"Expected: {expected_after.hex()}\n"
        f"Actual:   {after.hex()}\n{output}"
    )

    frame_pc = int.from_bytes(
        bytes(values(f"{SP-8+i:X}")[0]
              for i in range(4)),
        "little"
    )

    frame_psr = int.from_bytes(
        bytes(values(f"{SP-2+i:X}")[0]
              for i in range(2)),
        "little"
    )

    assert frame_pc == PC, output
    assert frame_psr == initial_psr, output

    if traced:
        trace_pc = int.from_bytes(
            bytes(values(f"{SP-8+i:X}")[1]
                  for i in range(4)),
            "little"
        )

        assert trace_pc == PC+3, output

    print(f"{name}: PASS")


byte_elements = [b"A", b"B", b"C", b"D"]

run_case(
    "MOVSB forward source page fault",
    0x0000, 0x61FE, 0x7100,
    byte_elements, 2, 0x6200
)

run_case(
    "MOVSB backward source page fault",
    0x0100, 0x6201, 0x7103,
    byte_elements, 2, 0x61FF
)

run_case(
    "MOVSB first-element destination protection",
    0x0000, 0x6100, 0x7200,
    byte_elements, 0, 0x7200, RO
)

run_case(
    "MOVSW cross-page destination protection",
    0x0001, 0x6100, 0x71FD,
    [b"AB", b"CD", b"EF"],
    1, 0x7200, RO
)

run_case(
    "MOVSD cross-page destination protection",
    0x0003, 0x6100, 0x71FA,
    [b"ABCD", b"EFGH", b"IJKL"],
    1, 0x7200, RO
)

run_case(
    "MOVSD cross-page destination residency",
    0x0003, 0x6100, 0x71FA,
    [b"ABCD", b"EFGH", b"IJKL"],
    1, 0x7200
)

run_case(
    "MOVSD deferred trace after string restart",
    0x0003, 0x6100, 0x71FA,
    [b"ABCD", b"EFGH", b"IJKL"],
    1, 0x7200, RO, traced=True
)

run_case(
    "MOVST translation-table page fault",
    0x0080, 0x6100, 0x7100,
    [bytes([n]) for n in range(4)],
    2, 0x8200, translated=b"ABCD"
)

run_case(
    "CMPSB source page fault",
    0x0004, 0x61FE, 0x7100,
    byte_elements, 2, 0x6200
)

run_case(
    "CMPSW destination page fault",
    0x0005, 0x6100, 0x71FE,
    [b"AB", b"CD", b"EF"],
    1, 0x7200
)

run_case(
    "CMPST translation-table page fault",
    0x0084, 0x6100, 0x7100,
    [bytes([n]) for n in range(4)],
    2, 0x8200, translated=b"ABCD"
)

run_case(
    "SKPSW while-match source page fault",
    0x020D, 0x61FE, 0x7100,
    [b"\x11\x11"] * 3,
    1, 0x6200, match=0x1111
)

run_case(
    "SKPST while-match translation fault",
    0x028C, 0x6100, 0x7100,
    [bytes([n]) for n in range(4)],
    2, 0x8200, translated=b"AAAA", match=0x41
)

print("ALL STRING RESTARTABILITY TESTS PASSED")
