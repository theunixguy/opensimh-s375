#!/usr/bin/env python3
"""NS32016 architectural instruction trace regression."""

import os
import re
import subprocess
from collections import defaultdict
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PC = 0x1000
SP0 = 0x9000
SP1 = 0xA000

TRC = 0x5030
SVC = 0x5060
IRQ = 0x5090

T = 0x0002
P = 0x0400
I = 0x0800

NOP = bytes.fromhex("A2")
RETT = bytes.fromhex("42 00")
RETI = bytes.fromhex("52")

# Original S375 software interrupt latch commands.
IRQ_SET = bytes.fromhex("54 A5 09 C0 FF FE 00")
IRQ_CLEAR = bytes.fromhex("54 A5 08 C0 FF FE 00")


class Test:
    def __init__(self, program, psr=0x0040, r0=0):
        self.commands = []
        self.expected = defaultdict(list)

        self.load(PC, program)

        # Original module.
        self.deposit(0x100, 0x123456, 4)

        # Exception-handler module.
        self.deposit(0x200, 0xABCDEF, 4)
        self.deposit(0x208, 0x5000, 4)

        # Distinct exception entry points.
        self.deposit(0x4000 + 9*4, 0x00300200, 4)
        self.deposit(0x4000 + 5*4, 0x00600200, 4)
        self.deposit(0x4000 + 0x15*4, 0x00900200, 4)

        self.load(TRC, RETT)
        self.load(SVC, RETT)
        self.load(IRQ, IRQ_CLEAR + RETI)

        for reg, value in {
            "bootmap": 0,
            "cfg": 1,
            "msr": 0,
            "ipl": 0,
            "intbase": 0x4000,
            "mod": 0x100,
            "sb": 0x123456,
            "sp0": SP0,
            "sp1": SP1,
            "pc": PC,
            "psr": psr,
            "r0": r0,
        }.items():
            self.reg(reg, value)

    def deposit(self, address, value, width):
        for i in range(width):
            self.commands.append(
                f"deposit {address+i:X} "
                f"{(value >> (8*i)) & 255:02X}"
            )

    def load(self, address, data):
        for i, value in enumerate(data):
            self.deposit(address+i, value, 1)

    def reg(self, name, value):
        self.commands.append(f"deposit {name} {value:X}")

    def check(self, name, value):
        self.commands.append(f"examine {name}")
        self.expected[name.upper()].append(value)

    def step(self, count=1, **expected):
        self.commands.append(f"step {count}")

        for name, value in expected.items():
            self.check(name, value)

    def frame(self, pc, psr, mod=0x100):
        data = (
            pc.to_bytes(4, "little")
            + mod.to_bytes(2, "little")
            + psr.to_bytes(2, "little")
        )

        for i, value in enumerate(data):
            self.check(f"{SP0-8+i:X}", value)

    def run(self, name):
        env = dict(os.environ)
        env.pop("S375_LEGACY_SOFTNET", None)
        env["S375_TEST_CLOCK_STEPS"] = "1"
        env["S375_QUIET"] = "1"

        proc = subprocess.run(
            [str(SIM)],
            input="\n".join(self.commands + ["exit", ""]),
            capture_output=True,
            text=True,
            timeout=15,
            check=True,
            env=env,
        )

        output = proc.stdout + proc.stderr

        assert "Unsupported instruction" not in output, output

        for reg, expected in self.expected.items():
            actual = [
                int(value, 16)
                for value in re.findall(
                    rf"(?m)^(?:sim>[ \t]*)*"
                    rf"{reg}:[ \t]*([0-9A-Fa-f]+)",
                    output
                )
            ]

            assert actual == expected, (
                f"{name}: {reg}: "
                f"expected {[hex(v) for v in expected]}, "
                f"got {[hex(v) for v in actual]}\n{output}"
            )

        print(f"{name}: PASS")


# 1. Normal execution with tracing disabled.
t = Test(NOP * 3)
t.step(3, pc=PC+3, psr=0x0040, sp0=SP0)
t.run("Untraced instruction execution")


# 2. Supervisor instruction tracing.
t = Test(NOP, psr=0x0040 | T)
t.step(pc=PC+1, psr=0x0040 | T | P)
t.step(pc=TRC, psr=0x0040, sp0=SP0-8)
t.frame(PC+1, 0x0040 | T)
t.run("Supervisor trace vector and exception frame")


# 3. User instruction tracing and continuous single stepping.
t = Test(NOP * 3, psr=0x0B40 | T)

t.step(pc=PC+1, psr=0x0B40 | T | P)

t.step(
    pc=TRC, psr=0x0840,
    sp0=SP0-8, sp1=SP1,
    mod=0x200, sb=0xABCDEF
)
t.frame(PC+1, 0x0B40 | T)

t.step(
    pc=PC+1, psr=0x0B40 | T,
    sp0=SP0, sp1=SP1,
    mod=0x100, sb=0x123456
)

t.step(pc=PC+2, psr=0x0B40 | T | P)
t.step(pc=TRC, sp0=SP0-8)
t.frame(PC+2, 0x0B40 | T)

t.run("User trace, RETT and consecutive instruction tracing")


# 4. Completed instruction effects survive trace entry.
# MOVQD $3,R0
t = Test(bytes.fromhex("DF 01"), psr=0x0040 | T)
t.step(pc=PC+2, r0=3)
t.step(pc=TRC, r0=3)
t.frame(PC+2, 0x0040 | T)
t.run("Completed register modification preserved")


# 5. Taken branches save their destination, not fall-through PC.
t = Test(bytes.fromhex("EA 08"), psr=0x0040 | T)
t.step(pc=PC+8)
t.step(pc=TRC)
t.frame(PC+8, 0x0040 | T)
t.run("Taken branch trace return address")


# 6. Setting T affects the following instruction.
# BISPSRB R0, where R0 contains T.
t = Test(bytes.fromhex("7C 03") + NOP, r0=T)
t.step(pc=PC+2, psr=0x0040 | T)
t.step(pc=PC+3, psr=0x0040 | T | P)
t.step(pc=TRC)
t.frame(PC+3, 0x0040 | T)
t.run("Trace enable takes effect on next instruction")


# 7. Clearing T does not cancel an already pending trace.
# BICPSRB R0, where R0 contains T.
t = Test(
    bytes.fromhex("7C 01") + NOP,
    psr=0x0040 | T, r0=T
)
t.step(pc=PC+2, psr=0x0040 | P)
t.step(pc=TRC, psr=0x0040)
t.frame(PC+2, 0x0040)
t.step(pc=PC+2, psr=0x0040)
t.step(pc=PC+3, psr=0x0040)
t.run("Trace disable preserves final pending trace")


# 8. P restored independently of T.
t = Test(NOP, psr=0x0040 | P)
t.step(pc=TRC, psr=0x0040)
t.frame(PC, 0x0040)
t.step(pc=PC, psr=0x0040)
t.run("Pending trace without trace-enable bit")


# 9. SVC takes priority and preserves the pending trace.
t = Test(bytes.fromhex("E2") + NOP, psr=0x0B40 | T)

t.step(pc=SVC, psr=0x0840)
t.frame(PC, 0x0B40 | T | P)

# Emulate the UNIX SVC handler advancing the saved PC.
t.deposit(SP0-8, PC+1, 4)

t.step(pc=PC+1, psr=0x0B40 | T | P)
t.step(pc=TRC, psr=0x0840)
t.frame(PC+1, 0x0B40 | T)

t.run("SVC priority and deferred trace delivery")


# 10. Real S375 interrupt arbitration takes priority over P.
t = Test(IRQ_SET + NOP, psr=0x0840 | T)

t.step(pc=PC+len(IRQ_SET), psr=0x0840 | T | P)

t.step(pc=IRQ, psr=0x0040)
t.frame(PC+len(IRQ_SET), 0x0840 | T | P)

# Acknowledge the software interrupt and execute RETI.
t.step(pc=IRQ+len(IRQ_CLEAR), psr=0x0040)
t.step(
    pc=PC+len(IRQ_SET),
    psr=0x0840 | T | P,
    sp0=SP0
)

t.step(pc=TRC, psr=0x0840)
t.frame(PC+len(IRQ_SET), 0x0840 | T)

t.run("Hardware interrupt priority and deferred trace delivery")


# 11. A traced WAIT defers TRC until an interrupt wakes the CPU.
t = Test(IRQ_SET + bytes.fromhex("B2") + NOP)

# Establish a pending but masked interrupt.
t.step(pc=PC+len(IRQ_SET))
t.reg("psr", 0x0040 | T)

t.step(
    pc=PC+len(IRQ_SET)+1,
    psr=0x0040 | T | P,
    waiting=1
)

# Remain asleep with the interrupt masked.
t.step(
    pc=PC+len(IRQ_SET)+1,
    waiting=1
)

# Debugger-assisted interrupt enable to test wakeup.
t.reg("psr", 0x0840 | T | P)

t.step(pc=IRQ, waiting=0)
t.step(pc=IRQ+len(IRQ_CLEAR))
t.step(pc=PC+len(IRQ_SET)+1)
t.step(pc=TRC)

t.frame(PC+len(IRQ_SET)+1, 0x0840 | T)

t.run("Traced WAIT defers trace until interrupt return")

print("ALL PROCESSOR TRACE TESTS PASSED")
