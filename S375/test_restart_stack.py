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

PSR_U = 0x0100
PSR_S = 0x0200
PSR_T = 0x0002
PSR_P = 0x0400

PAGES = {
    0x0000: 0x0000,
    0x0200: 0x0200,
    0x1000: 0x1000,
    0x3000: 0x3000,
    0x5000: 0x5000,
    0x7000: 0xA000,
    0x7200: 0xA200,
    0x8E00: 0x8E00,
}

OPCODES = {
    "SAVE": 0x62,
    "RESTORE": 0x72,
    "ENTER": 0x82,
    "EXIT": 0x92,
}


def physical(va):
    return PAGES[va & ~0x1FF] + (va & 0x1FF)


def run_case(name, operation, top, mask,
             badpage=None, protection=False,
             localsize=0, frame=None,
             user=False, alternate=True,
             trace=False):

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

    def putword(memory, va, word):
        for i, byte in enumerate(word.to_bytes(4, "little")):
            memory[physical(va+i)] = byte

    original_psr = 0x21

    if alternate:
        original_psr |= PSR_S

    if user:
        original_psr |= PSR_U

    if trace:
        original_psr |= PSR_T

    original_sp0 = 0x9000 if alternate else top
    original_sp1 = top if alternate else 0x9800

    original_fp = frame if frame is not None else 0x12345678

    original_regs = [
        0x11223300 + i for i in range(8)
    ]

    restored_regs = [
        0xAABBCC00 + i for i in range(8)
    ]

    saved_fp = 0x76543210

    initial = {
        physical(va): 0xA5
        for va in range(0x71C0, 0x7240)
    }

    final_regs = original_regs.copy()
    final_fp = original_fp
    final_sp = top

    accesses = []
    writes = {}

    program = bytes([OPCODES[operation], mask])

    if operation == "ENTER":
        assert 0 <= localsize < 64
        program += bytes([localsize])

    # Construct expected stack layout independently.
    if operation in ("SAVE", "ENTER"):

        if operation == "ENTER":
            final_sp -= 4
            accesses.append(final_sp)
            putword(writes, final_sp, original_fp)
            final_fp = final_sp
            final_sp -= localsize

        for i in range(8):
            if mask & (1 << i):
                final_sp -= 4
                accesses.append(final_sp)
                putword(
                    writes, final_sp, original_regs[i]
                )

    else:

        for i in range(8):
            if mask & (1 << i):
                number = 7 - i
                accesses.append(final_sp)

                putword(
                    initial, final_sp,
                    restored_regs[number]
                )

                final_regs[number] = restored_regs[number]
                final_sp += 4

        if operation == "EXIT":
            accesses.append(original_fp)
            putword(initial, original_fp, saved_fp)
            final_fp = saved_fp
            final_sp = original_fp + 4

    final_memory = initial.copy()
    final_memory.update(writes)

    # Determine the first byte that should fault.
    fault_address = next(
        (
            address + i
            for address in accesses
            for i in range(4)
            if ((address+i) & ~0x1FF) == badpage
        ),
        None
    )

    reg("bootmap", 0)
    reg("cfg", 4)

    deposit(PTB, TABLE | 7, 4)

    for va in PAGES:
        setpage(va, 7)

    if badpage is not None:
        flags = 0

        if protection:
            flags = 5 if user else 1

        setpage(badpage, flags)

    deposit(0x100, 0x123456, 4)
    deposit(0x200, 0xABCDEF, 4)
    deposit(0x208, ABORT, 4)

    deposit(INTBASE + 2*4, 0x00000200, 4)
    deposit(INTBASE + 9*4, 0x01000200, 4)

    # Both handlers contain RETT 0.
    deposit(ABORT, 0x42)
    deposit(ABORT + 1, 0)
    deposit(TRACE, 0x42)
    deposit(TRACE + 1, 0)

    for i, byte in enumerate(program):
        deposit(PC+i, byte)

    for address, byte in initial.items():
        deposit(address, byte)

    reg("ptb0", PTB)
    reg("msr", 0x30000)
    reg("intbase", INTBASE)
    reg("mod", 0x100)
    reg("sb", 0x123456)
    reg("sp0", original_sp0)
    reg("sp1", original_sp1)
    reg("fp", original_fp)
    reg("psr", original_psr)

    for i, value in enumerate(original_regs):
        reg(f"r{i}", value)

    reg("pc", PC)

    frame_addresses = [
        physical(original_sp0 - 8 + i)
        for i in range(8)
    ]

    observed_addresses = sorted(
        set(initial) | set(final_memory)
        | set(frame_addresses)
    )

    def observe_state():
        for name in ["pc", "psr", "sp0", "sp1", "fp"]:
            examine(name)

        for i in range(8):
            examine(f"r{i}")

        for address in observed_addresses:
            examine(f"{address:X}")

    commands.append("step 1")
    observe_state()

    if fault_address is not None:

        examine("eia")

        # The exception handler legitimately writes its
        # eight-byte frame to the supervisor stack.
        exception_frame = (
            PC.to_bytes(4, "little")
            + (0x100).to_bytes(2, "little")
            + original_psr.to_bytes(2, "little")
        )

        after_abort = initial.copy()

        for address, byte in zip(
                frame_addresses, exception_frame):
            after_abort[address] = byte

        setpage(badpage, 7)

        commands.append("step 1")
        examine("pc")

        commands.append("step 1")
        observe_state()

    if trace:
        commands.append("step 1")
        examine("pc")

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
            actual = values(f"{address:X}")[index]
            check(
                f"memory {address:06X}",
                actual, expected
            )

    check("simulator exit", result.returncode, 0)

    if fault_address is not None:

        expected_pc = [ABORT, PC, PC+len(program)]
        final_index = 1

        check("fault address", values("eia"),
              [fault_address])

        check("abort supervisor SP",
              values("sp0")[0],
              original_sp0-8)

        check("abort alternate SP",
              values("sp1")[0],
              original_sp1)

        check("abort FP", values("fp")[0], original_fp)

        for i, value in enumerate(original_regs):
            check(
                f"abort R{i}",
                values(f"r{i}")[0],
                value
            )

        snapshot(after_abort, 0)

        # Include legitimate residual exception-frame
        # bytes when checking the completed operation.
        final_memory = after_abort.copy()
        final_memory.update(writes)

    else:

        expected_pc = [PC+len(program)]
        final_index = 0

    if trace:
        expected_pc.append(TRACE)

    check("PC sequence", values("pc"), expected_pc)

    expected_sp0 = original_sp0 if alternate else final_sp
    expected_sp1 = final_sp if alternate else original_sp1

    check("final SP0", values("sp0")[-1], expected_sp0)
    check("final SP1", values("sp1")[-1], expected_sp1)
    check("final FP", values("fp")[-1], final_fp)

    expected_psr = original_psr

    if trace:
        expected_psr |= PSR_P

    check("final PSR", values("psr")[-1], expected_psr)

    for i, value in enumerate(final_regs):
        check(
            f"final R{i}",
            values(f"r{i}")[-1],
            value
        )

    snapshot(final_memory, final_index)

    print(f"{name}: PASS")


cases = [

    (
        "SAVE later stack page not resident",
        "SAVE", 0x7210, 0xFF,
        dict(badpage=0x7000)
    ),

    (
        "SAVE later stack page write-protected",
        "SAVE", 0x7210, 0xFF,
        dict(badpage=0x7000, protection=True)
    ),

    (
        "SAVE unaligned cross-page write",
        "SAVE", 0x7202, 0x01,
        dict(badpage=0x7200, protection=True)
    ),

    (
        "SAVE sparse register mask",
        "SAVE", 0x7208, 0x85,
        dict(badpage=0x7000)
    ),

    (
        "SAVE supervisor stack and abort frame",
        "SAVE", 0x7210, 0xFF,
        dict(badpage=0x7000, alternate=False)
    ),

    (
        "SAVE user stack write protection",
        "SAVE", 0x7210, 0xFF,
        dict(badpage=0x7000, protection=True, user=True)
    ),

    (
        "SAVE empty register list",
        "SAVE", 0x7200, 0,
        dict(badpage=0x7000)
    ),

    (
        "ENTER saved frame pointer page fault",
        "ENTER", 0x7210, 0x85,
        dict(badpage=0x7200, localsize=8)
    ),

    (
        "ENTER register save page not resident",
        "ENTER", 0x7220, 0xFF,
        dict(badpage=0x7000, localsize=32)
    ),

    (
        "ENTER register save page write-protected",
        "ENTER", 0x7220, 0xFF,
        dict(badpage=0x7000, protection=True,
             localsize=32)
    ),

    (
        "ENTER reserves inaccessible local storage",
        "ENTER", 0x7210, 0,
        dict(badpage=0x7000, localsize=32)
    ),

    (
        "ENTER deferred trace after retry",
        "ENTER", 0x7220, 0xFF,
        dict(badpage=0x7000, localsize=32, trace=True)
    ),

    (
        "RESTORE later stack page not resident",
        "RESTORE", 0x71F0, 0xFF,
        dict(badpage=0x7200)
    ),

    (
        "RESTORE unaligned cross-page read",
        "RESTORE", 0x71FE, 0x01,
        dict(badpage=0x7200)
    ),

    (
        "RESTORE user register-state rollback",
        "RESTORE", 0x71F0, 0xFF,
        dict(badpage=0x7200, user=True)
    ),

    (
        "RESTORE sparse register mask",
        "RESTORE", 0x71F8, 0xA1,
        dict(badpage=0x7200)
    ),

    (
        "EXIT register restore page fault",
        "EXIT", 0x71F0, 0xFF,
        dict(badpage=0x7200, frame=0x7230)
    ),

    (
        "EXIT saved frame pointer page fault",
        "EXIT", 0x71E0, 0xA1,
        dict(badpage=0x7200, frame=0x7200)
    ),

    (
        "EXIT user frame pointer rollback",
        "EXIT", 0x71E0, 0xA1,
        dict(badpage=0x7200, frame=0x7200, user=True)
    ),

    (
        "EXIT deferred trace after retry",
        "EXIT", 0x71E0, 0xA1,
        dict(badpage=0x7200, frame=0x7200, trace=True)
    ),

]

for name, operation, top, mask, options in cases:
    run_case(name, operation, top, mask, **options)

print()
print(f"Scenarios passed: {len(cases)}")
print("ALL STACK RESTARTABILITY TESTS PASSED")
