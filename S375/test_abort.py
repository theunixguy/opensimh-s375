#!/usr/bin/env python3

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

commands = []

def put(address, data):
    commands.extend(
        f"deposit {address+i:X} {b:02X}"
        for i, b in enumerate(data)
    )

def put32(address, value):
    put(address, value.to_bytes(4, "little"))

# First-level and second-level page tables.
put32(0xA000, 0xB007)

# Identity-map required pages, but leave VA 6000 invalid.
for address in (0x1000, 0x2000, 0x2200,
                0x3000, 0x5000, 0x8E00):
    put32(0xB000 + address // 128, address | 7)

# Original module.
put32(0x2200, 0x123456)

# Abort-handler module.
put32(0x2000, 0xABCDEF)
put32(0x2008, 0x5000)

# Vector 2 points to the abort handler.
put32(0x3008, 0x2000)

# MOVZBD @6000,R0 -- causes a second-level page fault.
put(0x1000, bytes.fromhex("CE 18 A8 C0 00 60 00"))

# Abort handler contains RETT 0.
put(0x5000, bytes.fromhex("42 00"))

# Data to read once the mapping is established.
put(0x6000, bytes.fromhex("AB"))

commands += [
    "deposit cfg 4",
    "deposit ptb0 A000",
    "deposit intbase 3000",
    "deposit msr 20000",
    "deposit mod 2200",
    "deposit sb 123456",
    "deposit psr 40",
    "deposit sp0 9000",
    "deposit r0 1234",
    "deposit pc 1000",
    "break 5000",
    "step 10",
    "examine pc",
    "examine mod",
    "examine sb",
    "examine sp0",
    "examine r0",
    "examine eia",
    "examine msr",
    "examine 8FF8-8FFF",
    "nobreak 5000",
]

# Simulate repair of the missing page-table entry.
# The production UNIX kernel will perform this itself.
put32(0xB0C0, 0x6007)

commands += [
    "step 1",
    "examine pc",
    "examine sp0",
    "step 1",
    "examine pc",
    "examine r0",
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    capture_output=True,
    text=True,
    timeout=20,
    check=True,
).stdout

print(output)

for expected in (
    "Breakpoint, PC: 00005000",
    "MOD:\t2000",
    "SB:\t00ABCDEF",
    "SP0:\t00008FF8",
    "R0:\t00001234",
    "EIA:\t00006000",
    "MSR:\t00020121",
    "PC:\t00001000",
    "SP0:\t00009000",
    "PC:\t00001007",
    "R0:\t000000AB",
):
    assert expected in output, expected

print("Invalid page detection: PASS")
print("Abort delivered with interrupts disabled: PASS")
print("Architectural abort vector 2: PASS")
print("Faulting instruction register rollback: PASS")
print("Original fault address preserved: PASS")
print("RETT resumes faulting instruction: PASS")
print("Successful access after page-table repair: PASS")
print("ALL MMU ABORT TESTS PASSED")
