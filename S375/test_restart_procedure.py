#!/usr/bin/env python3

import os
import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PC = 0x1000
ABORT = 0x5000
TRACE = 0x5100
PTB = 0x4000
TABLE = 0xC000
INTBASE = 0x3000

OLD_MOD = 0x0100
OLD_SB = 0x00123456
NEW_MOD = 0x6400
NEW_SB = 0x00112233
NEW_PC = 0x1040

DESCRIPTOR = 0x61FE

PAGES = {
    0x0000: 0x0000,
    0x0200: 0x0200,
    0x1000: 0x1000,
    0x3000: 0x3000,
    0x5000: 0x5000,
    0x6000: 0xD000,
    0x6200: 0xD200,
    0x6400: 0xE000,
    0x7000: 0xA000,
    0x7200: 0xA200,
    0x8E00: 0x8E00,
}


def physical(va):
    return PAGES[va & ~0x1FF] + (va & 0x1FF)


def run_case(name, operation, sp, fault,
             protection=False, user=False,
             alternate=True, trace=False,
             indirect=False):

    commands = []

    def deposit(address, value, width=1):
        for i in range(width):
            commands.append(
                f"deposit {address+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def putword(va, value, width=4):
        for i in range(width):
            deposit(
                physical(va+i),
                (value >> (8*i)) & 255
            )

    def reg(name, value):
        commands.append(f"deposit {name} {value:X}")

    def examine(name):
        commands.append(f"examine {name}")

    def setpage(va, flags):
        pte = TABLE + ((va & 0xFE00) >> 7)
        deposit(pte, PAGES[va] | flags, 4)

    original_psr = 0x21

    if alternate:
        original_psr |= 0x0200

    if user:
        original_psr |= 0x0100

    if trace:
        original_psr |= 0x0002

    original_sp0 = 0x9000 if alternate else sp
    original_sp1 = sp if alternate else 0x9800

    original_fp = DESCRIPTOR if indirect else 0x12345678

    initial = {
        physical(va): 0xA5
        for va in range(0x71E0, 0x7220)
    }

    writes = {}

    def memory_word(memory, va, value, width=4):
        for i in range(width):
            memory[physical(va+i)] = (
                value >> (8*i)
            ) & 255

    final_mod = OLD_MOD
    final_sb = OLD_SB
    final_sp = sp
    final_pc = NEW_PC

    # Generate canonical instructions and independently
    # construct their expected final stack contents.

    if operation == "BSR":
        program = bytes.fromhex("02 20")
        final_pc = PC + 0x20
        final_sp -= 4

        memory_word(
            writes, final_sp, PC+len(program)
        )

    elif operation == "JSR":

        if indirect:
            # JSR 0(0(FP))
            program = bytes.fromhex("7F 86 00 00")
        else:
            # JSR 0(R0)
            program = bytes.fromhex("7F 46 00")

        final_sp -= 4

        memory_word(
            writes, final_sp, PC+len(program)
        )

    elif operation == "RET":
        program = bytes.fromhex("12 04")

        memory_word(initial, sp, NEW_PC)

        final_sp += 8

    elif operation in ("CXP", "CXPD"):

        if operation == "CXP":
            program = bytes.fromhex("22 00")
            mod_width = 2
        else:
            # CXPD 0(R0)
            program = bytes.fromhex("7F 40 00")
            mod_width = 4

        final_sp -= 4

        memory_word(
            writes, final_sp, OLD_MOD, mod_width
        )

        final_sp -= 4

        memory_word(
            writes, final_sp, PC+len(program)
        )

        final_mod = NEW_MOD
        final_sb = NEW_SB

    elif operation == "RXP":
        program = bytes.fromhex("32 04")

        memory_word(initial, sp, NEW_PC)
        memory_word(initial, sp+4, NEW_MOD, 2)

        final_sp += 12
        final_mod = NEW_MOD
        final_sb = NEW_SB

    else:
        raise AssertionError(operation)

    reg("bootmap", 0)
    reg("cfg", 4)

    deposit(PTB, TABLE | 7, 4)

    for va in PAGES:
        setpage(va, 7)

    badpage = fault & ~0x1FF

    flags = 0

    if protection:
        flags = 5 if user else 1

    setpage(badpage, flags)

    # Original module descriptor and link base.
    putword(OLD_MOD, OLD_SB)
    putword(OLD_MOD+4, DESCRIPTOR)

    # Called module.
    putword(NEW_MOD, NEW_SB)
    putword(NEW_MOD+8, NEW_PC-0x20)

    # External procedure descriptor or indirect JSR pointer.
    if operation == "JSR" and indirect:
        putword(DESCRIPTOR, NEW_PC)
    else:
        putword(
            DESCRIPTOR,
            (0x20 << 16) | NEW_MOD
        )

    # Abort and trace exception descriptors.
    putword(0x200, 0xABCDEF)
    putword(0x208, ABORT)

    putword(INTBASE+2*4, 0x00000200)
    putword(INTBASE+9*4, 0x01000200)

    deposit(ABORT, 0x42)
    deposit(ABORT+1, 0)
    deposit(TRACE, 0x42)
    deposit(TRACE+1, 0)

    for i, byte in enumerate(program):
        deposit(PC+i, byte)

    for address, byte in initial.items():
        deposit(address, byte)

    original_r0 = (
        DESCRIPTOR if operation == "CXPD" else NEW_PC
    )

    reg("ptb0", PTB)
    reg("msr", 0x30000)
    reg("intbase", INTBASE)
    reg("mod", OLD_MOD)
    reg("sb", OLD_SB)
    reg("sp0", original_sp0)
    reg("sp1", original_sp1)
    reg("fp", original_fp)
    reg("r0", original_r0)
    reg("r1", 0xAABBCCDD)
    reg("psr", original_psr)
    reg("pc", PC)

    frame_addresses = [
        physical(original_sp0-8+i)
        for i in range(8)
    ]

    addresses = sorted(
        set(initial) | set(writes) | set(frame_addresses)
    )

    def observe():
        for register in [
            "pc", "psr", "sp0", "sp1",
            "fp", "mod", "sb", "r0", "r1"
        ]:
            examine(register)

        for address in addresses:
            examine(f"{address:X}")

    commands.append("step 1")
    observe()
    examine("eia")

    # Repair the unavailable or write-protected page.
    setpage(badpage, 7)

    # Return from the abort handler.
    commands.append("step 1")

    for register in ["pc", "mod", "sb"]:
        examine(register)

    # Retry the original procedure instruction.
    commands.append("step 1")
    observe()

    if trace:
        commands.append("step 1")
        examine("pc")

        for address in range(original_sp0-8, original_sp0-4):
            examine(f"{physical(address):X}")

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

    def snapshot(memory, index):
        for address, expected in memory.items():
            check(
                f"memory {address:06X}",
                values(f"{address:X}")[index],
                expected
            )

    check("simulator exit", result.returncode, 0)

    expected_pcs = [ABORT, PC, final_pc]

    if trace:
        expected_pcs.append(TRACE)

    check("PC sequence", values("pc"), expected_pcs)
    check("fault address", values("eia"), [fault])

    check("abort SP0", values("sp0")[0],
          original_sp0-8)

    check("abort SP1", values("sp1")[0],
          original_sp1)

    check("FP preservation", values("fp"),
          [original_fp, original_fp])

    check("R0 preservation", values("r0"),
          [original_r0, original_r0])

    check("R1 preservation", values("r1"),
          [0xAABBCCDD, 0xAABBCCDD])

    # Exception entry legitimately switches modules.
    # RETT must restore the original module before retry.
    check("MOD sequence", values("mod"),
          [0x200, OLD_MOD, final_mod])

    check("SB sequence", values("sb"),
          [0xABCDEF, OLD_SB, final_sb])

    exception_frame = (
        PC.to_bytes(4, "little")
        + OLD_MOD.to_bytes(2, "little")
        + original_psr.to_bytes(2, "little")
    )

    after_abort = initial.copy()

    for address, byte in zip(
            frame_addresses, exception_frame):
        after_abort[address] = byte

    # No procedure-frame writes may have occurred.
    snapshot(after_abort, 0)

    final_memory = after_abort.copy()
    final_memory.update(writes)

    snapshot(final_memory, 1)

    check(
        "final SP0",
        values("sp0")[-1],
        original_sp0 if alternate else final_sp
    )

    check(
        "final SP1",
        values("sp1")[-1],
        final_sp if alternate else original_sp1
    )

    expected_psr = original_psr

    if trace:
        expected_psr |= 0x0400

    check(
        "final PSR",
        values("psr")[-1],
        expected_psr
    )

    if trace:
        trace_pc = bytes(
            values(f"{physical(address):X}")[-1]
            for address in range(
                original_sp0-8, original_sp0-4
            )
        )

        check(
            "trace return PC",
            int.from_bytes(trace_pc, "little"),
            final_pc
        )

    print(f"{name}: PASS")


cases = [

    (
        "BSR cross-page return-address protection",
        "BSR", 0x7202, 0x7200,
        dict(protection=True)
    ),

    (
        "BSR missing stack page",
        "BSR", 0x7202, 0x7200,
        {}
    ),

    (
        "BSR user stack write protection",
        "BSR", 0x7202, 0x7200,
        dict(protection=True, user=True)
    ),

    (
        "BSR deferred trace at branch target",
        "BSR", 0x7202, 0x7200,
        dict(protection=True, trace=True)
    ),

    (
        "JSR cross-page return-address protection",
        "JSR", 0x7202, 0x7200,
        dict(protection=True)
    ),

    (
        "JSR missing indirect-address page",
        "JSR", 0x7210, 0x6200,
        dict(indirect=True)
    ),

    (
        "RET cross-page return-address read",
        "RET", 0x71FE, 0x7200,
        {}
    ),

    (
        "RET user stack and parameter adjustment",
        "RET", 0x71FE, 0x7200,
        dict(user=True)
    ),

    (
        "CXP second stack slot not resident",
        "CXP", 0x7204, 0x71FC,
        {}
    ),

    (
        "CXP second stack slot write-protected",
        "CXP", 0x7204, 0x71FC,
        dict(protection=True)
    ),

    (
        "CXP unaligned saved MOD protection",
        "CXP", 0x7203, 0x7200,
        dict(protection=True)
    ),

    (
        "CXP link descriptor page fault",
        "CXP", 0x7210, 0x6200,
        {}
    ),

    (
        "CXP new module page fault",
        "CXP", 0x7210, 0x6400,
        {}
    ),

    (
        "CXP supervisor stack and exception frame",
        "CXP", 0x7210, 0x6200,
        dict(alternate=False)
    ),

    (
        "CXPD second stack slot write-protected",
        "CXPD", 0x7204, 0x71FC,
        dict(protection=True)
    ),

    (
        "CXPD unaligned saved MOD protection",
        "CXPD", 0x7203, 0x7200,
        dict(protection=True)
    ),

    (
        "CXPD external descriptor page fault",
        "CXPD", 0x7210, 0x6200,
        {}
    ),

    (
        "CXPD new module page fault",
        "CXPD", 0x7210, 0x6400,
        {}
    ),

    (
        "CXPD user call-frame protection",
        "CXPD", 0x7204, 0x71FC,
        dict(protection=True, user=True)
    ),

    (
        "RXP return-address page fault",
        "RXP", 0x71FE, 0x7200,
        {}
    ),

    (
        "RXP saved MOD page fault",
        "RXP", 0x71FB, 0x7200,
        {}
    ),

    (
        "RXP restored module page fault",
        "RXP", 0x7210, 0x6400,
        {}
    ),

    (
        "RXP deferred trace at return target",
        "RXP", 0x7210, 0x6400,
        dict(trace=True)
    ),

]

for name, operation, sp, fault, options in cases:
    run_case(name, operation, sp, fault, **options)

print()
print(f"Scenarios passed: {len(cases)}")
print("ALL PROCEDURE RESTARTABILITY TESTS PASSED")
