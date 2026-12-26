#!/usr/bin/env python3

import os
import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PC = 0x1000
ABORT = 0x5000
TRACE = 0x5100
SVC = 0x5200
RETURN = 0x1040

PTB = 0x4000
TABLE = 0xC000

OLD_MOD = 0x100
OLD_SB = 0x123456
NEW_MOD = 0x6400
NEW_SB = 0x112233

PAGES = {
    0x0000: 0x0000,
    0x0200: 0x0200,
    0x1000: 0x1000,
    0x3000: 0x3000,
    0x3200: 0x3200,
    0x5000: 0x5000,
    0x5200: 0x5200,
    0x6000: 0xD000,
    0x6200: 0xD200,
    0x6400: 0xE000,
    0x7000: 0xA000,
    0x7200: 0xA200,
    0x8E00: 0x8E00,
}


def physical(va):
    return PAGES[va & ~0x1FF] + (va & 0x1FF)


class Machine:

    def __init__(self, name, intbase=0x31F0):
        self.name = name
        self.commands = []
        self.output = ""

        self.reg("bootmap", 0)
        self.reg("cfg", 4)

        self.deposit(PTB, TABLE | 7, 4)

        for page in PAGES:
            self.setpage(page, 7)

        self.word(OLD_MOD, OLD_SB)
        self.word(0x200, 0xABCDEF)
        self.word(0x208, ABORT)

        self.word(NEW_MOD, NEW_SB)
        self.word(NEW_MOD+8, SVC)

        self.word(intbase+2*4, 0x00000200)
        self.word(intbase+5*4, NEW_MOD)
        self.word(intbase+9*4, 0x01000200)

        for address in [ABORT, TRACE, SVC]:
            self.word(address, 0x42, 1)
            self.word(address+1, 0, 1)

        self.reg("ptb0", PTB)
        self.reg("msr", 0x30000)
        self.reg("intbase", intbase)
        self.reg("mod", OLD_MOD)
        self.reg("sb", OLD_SB)
        self.reg("fp", 0x12345678)
        self.reg("r0", 0x6000)
        self.reg("r1", 0xAABBCCDD)
        self.reg("pc", PC)

    def deposit(self, address, value, width=1):
        for i in range(width):
            self.commands.append(
                f"deposit {address+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def word(self, va, value, width=4):
        for i in range(width):
            self.deposit(
                physical(va+i),
                (value >> (8*i)) & 255
            )

    def reg(self, name, value):
        self.commands.append(f"deposit {name} {value:X}")

    def setpage(self, va, flags):
        pte = TABLE + ((va & 0xFE00) >> 7)
        self.deposit(pte, PAGES[va] | flags, 4)

    def examine(self, name):
        self.commands.append(f"examine {name}")

    def step(self):
        self.commands.append("step 1")

    def program(self, data):
        for i, byte in enumerate(data):
            self.word(PC+i, byte, 1)

    def state(self):
        for name in [
            "pc", "psr", "sp0", "sp1", "mod",
            "sb", "fp", "r0", "r1"
        ]:
            self.examine(name)

    def memory(self, addresses):
        for address in addresses:
            self.examine(f"{physical(address):X}")

    def run(self):
        self.commands.append("quit")

        env = os.environ.copy()
        env["S375_QUIET"] = "1"
        env["S375_TEST_CLOCK_STEPS"] = "1"

        result = subprocess.run(
            [str(SIM)],
            input="\n".join(self.commands) + "\n",
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            env=env,
            timeout=30
        )

        self.output = result.stdout
        self.check("simulator exit", result.returncode, 0)

    def values(self, name):
        pattern = (
            r"(?im)^(?:sim>[ \t]*)*[ \t]*"
            + re.escape(str(name))
            + r":[ \t]*([0-9a-f]+)"
        )

        return [
            int(value, 16)
            for value in re.findall(pattern, self.output)
        ]

    def check(self, label, actual, expected):
        if actual != expected:
            print(self.output)
            raise AssertionError(
                f"{self.name}: {label}: "
                f"expected {expected!r}, got {actual!r}"
            )

    def frame(self, va, index=0):
        return bytes(
            self.values(f"{physical(va+i):X}")[index]
            for i in range(8)
        )

    def passed(self):
        print(f"{self.name}: PASS")


def frame_data(pc, mod, psr):
    return (
        pc.to_bytes(4, "little")
        + mod.to_bytes(2, "little")
        + psr.to_bytes(2, "little")
    )


def return_case(name, opcode, sp, fault,
                return_psr=0x0321,
                alternate=False, trace=False):

    m = Machine(name)

    program = (
        bytes.fromhex("42 04")
        if opcode == "RETT"
        else bytes.fromhex("52")
    )

    original_psr = 0x0221 if alternate else 0x0021

    original_sp0 = 0x9000 if alternate else sp
    original_sp1 = sp if alternate else 0x9800

    m.program(program)

    m.reg("psr", original_psr)
    m.reg("sp0", original_sp0)
    m.reg("sp1", original_sp1)

    original_frame = frame_data(
        RETURN, NEW_MOD, return_psr
    )

    for i, byte in enumerate(original_frame):
        m.word(sp+i, byte, 1)

    badpage = fault & ~0x1FF
    m.setpage(badpage, 0)

    abort_frame_address = original_sp0-8

    addresses = sorted(
        set(range(sp, sp+8))
        | set(range(abort_frame_address, original_sp0))
    )

    m.step()
    m.state()
    m.examine("eia")
    m.memory(addresses)

    m.setpage(badpage, 7)

    # Return from the nested ABT handler.
    m.step()
    m.examine("pc")
    m.examine("mod")
    m.examine("sb")

    # Retry the original RETT or RETI.
    m.step()
    m.state()
    m.memory(addresses)

    if trace:
        m.step()
        m.examine("pc")

    m.run()

    expected_pc = [ABORT, PC, RETURN]

    if trace:
        expected_pc.append(TRACE)

    m.check("PC sequence", m.values("pc"), expected_pc)
    m.check("fault address", m.values("eia"), [fault])

    m.check("MOD sequence", m.values("mod"),
            [0x200, OLD_MOD, NEW_MOD])

    m.check("SB sequence", m.values("sb"),
            [0xABCDEF, OLD_SB, NEW_SB])

    m.check("abort SP0", m.values("sp0")[0],
            original_sp0-8)

    m.check("abort SP1", m.values("sp1")[0],
            original_sp1)

    m.check("original return frame",
            m.frame(sp, 0), original_frame)

    m.check("return frame after retry",
            m.frame(sp, 1), original_frame)

    m.check("nested abort frame",
            m.frame(abort_frame_address, 0),
            frame_data(PC, OLD_MOD, original_psr))

    expected_sp0 = original_sp0
    expected_sp1 = original_sp1

    if alternate:
        expected_sp1 += 8
    else:
        expected_sp0 += 8

    if opcode == "RETT":

        # Parameter adjustment uses the stack selected
        # by the newly restored PSR.
        if return_psr & 0x0200:
            expected_sp1 += 4
        else:
            expected_sp0 += 4

    m.check("final SP0", m.values("sp0")[-1],
            expected_sp0)

    m.check("final SP1", m.values("sp1")[-1],
            expected_sp1)

    m.check("restored PSR", m.values("psr")[-1],
            return_psr)

    m.check("FP preservation", m.values("fp"),
            [0x12345678, 0x12345678])

    m.check("R0 preservation", m.values("r0"),
            [0x6000, 0x6000])

    m.check("R1 preservation", m.values("r1"),
            [0xAABBCCDD, 0xAABBCCDD])

    m.passed()


def entry_retry(name, badpage, expected_fault):

    m = Machine(name)

    sp0 = 0x9000
    psr = 0x0321

    m.program(bytes.fromhex("E2"))
    m.reg("psr", psr)
    m.reg("sp0", sp0)
    m.reg("sp1", 0x9800)

    for address in range(sp0-8, sp0):
        m.word(address, 0xA5, 1)

    m.setpage(badpage, 0)

    # SVC entry faults; the valid ABT handler is entered.
    m.step()
    m.state()
    m.examine("eia")
    m.memory(range(sp0-8, sp0))

    m.setpage(badpage, 7)

    m.step()
    m.examine("pc")

    # Retry the SVC after paging in its descriptor.
    m.step()
    m.state()
    m.memory(range(sp0-8, sp0))

    m.run()

    m.check("PC sequence", m.values("pc"),
            [ABORT, PC, SVC])

    m.check("preserved entry fault address",
            m.values("eia"), [expected_fault])

    m.check("module sequence", m.values("mod"),
            [0x200, NEW_MOD])

    m.check("SB sequence", m.values("sb"),
            [0xABCDEF, NEW_SB])

    m.check("supervisor stack",
            m.values("sp0"), [sp0-8, sp0-8])

    m.check("user stack preserved",
            m.values("sp1"), [0x9800, 0x9800])

    expected_frame = frame_data(PC, OLD_MOD, psr)

    m.check("abort frame",
            m.frame(sp0-8, 0), expected_frame)

    m.check("retried SVC frame",
            m.frame(sp0-8, 1), expected_frame)

    m.passed()


def entry_failure(name, sp0, badpages, expected_fault,
                  write_fault=False, ordinary=False,
                  intbase=0x31F0):

    m = Machine(name, intbase=intbase)

    psr = 0x21

    m.reg("psr", psr)
    m.reg("sp0", sp0)
    m.reg("sp1", 0x9800)
    m.reg("eia", 0xDEAD)

    if ordinary:
        # MOVD 0(R0),R1: R0 points to the missing page.
        m.program(bytes.fromhex("57 40 00"))
        m.setpage(0x6000, 0)
    else:
        m.program(bytes.fromhex("E2"))

    for address in range(sp0-8, sp0):
        m.word(address, 0xA5, 1)

    for page, flags in badpages.items():
        m.setpage(page, flags)

    # The exception cannot be delivered. The simulator
    # must stop without recursively attempting more ABTs.
    m.step()
    m.state()
    m.examine("eia")
    m.examine("msr")
    m.memory(range(sp0-8, sp0))

    m.run()

    m.check(
        "terminal abort-entry diagnostic",
        "Fault during MMU abort entry" in m.output,
        True
    )

    m.check("original PC", m.values("pc"), [PC])
    m.check("original PSR", m.values("psr"), [psr])
    m.check("original SP0", m.values("sp0"), [sp0])
    m.check("original SP1", m.values("sp1"), [0x9800])
    m.check("original MOD", m.values("mod"), [OLD_MOD])
    m.check("original SB", m.values("sb"), [OLD_SB])

    m.check("original R1",
            m.values("r1"), [0xAABBCCDD])

    m.check("latest MMU fault address",
            m.values("eia"), [expected_fault])

    msr = m.values("msr")[0]

    m.check("MMU fault indication", msr & 1, 1)

    m.check(
        "MMU read/write fault status",
        msr & 0x100,
        0 if write_fault else 0x100
    )

    m.check("unmodified exception stack",
            m.frame(sp0-8), bytes([0xA5]*8))

    m.passed()


total = 0

for opcode in ["RETT", "RETI"]:

    return_case(
        f"{opcode} cross-page return PC",
        opcode, 0x71FE, 0x7200
    )
    total += 1

    return_case(
        f"{opcode} saved MOD page fault",
        opcode, 0x71FC, 0x7200
    )
    total += 1

    return_case(
        f"{opcode} saved PSR page fault",
        opcode, 0x71FA, 0x7200
    )
    total += 1

    return_case(
        f"{opcode} restored module page fault",
        opcode, 0x7210, 0x6400
    )
    total += 1

return_case(
    "RETT supervisor stack parameter adjustment",
    "RETT", 0x7210, 0x6400,
    return_psr=0x0021
)
total += 1

return_case(
    "RETT alternate stack rollback",
    "RETT", 0x71FE, 0x7200,
    alternate=True,
    return_psr=0x0021
)
total += 1

return_case(
    "RETI restores pending processor trace",
    "RETI", 0x7210, 0x6400,
    return_psr=0x0421,
    trace=True
)
total += 1

entry_retry(
    "SVC entry vector page fault and retry",
    0x3200, 0x3204
)
total += 1

entry_retry(
    "SVC entry module page fault and retry",
    0x6400, 0x6400
)
total += 1

entry_failure(
    "SVC and ABT cross-page stack protection",
    0x7204,
    {0x7000: 1},
    0x71FC,
    write_fault=True
)
total += 1

entry_failure(
    "SVC and ABT interrupt table unavailable",
    0x9000,
    {0x3000: 0},
    0x3008,
    intbase=0x3000
)
total += 1

entry_failure(
    "ABT handler module unavailable",
    0x9000,
    {0x0200: 0, 0x6400: 0},
    0x0200
)
total += 1

entry_failure(
    "Instruction abort followed by abort-stack fault",
    0x7204,
    {0x7000: 0},
    0x71FC,
    write_fault=True,
    ordinary=True
)
total += 1

print()
print(f"Scenarios passed: {total}")
print("ALL EXCEPTION RESTARTABILITY TESTS PASSED")
