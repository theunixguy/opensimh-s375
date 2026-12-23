#!/usr/bin/env python3
"""WD controller completion interrupts and priority masking."""

import subprocess
import sys
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"
IMG = Path(sys.argv[1]).resolve()

commands = [f"attach -r wd3 {IMG}"]

def put(address, data):
    commands.extend(
        f"deposit {address+i:X} {byte:02X}"
        for i, byte in enumerate(data)
    )

program = bytes.fromhex(
    "54 A5 04 C0 FF FE 00 "
    "54 A5 58 C0 FF FC 0C "
    "54 A5 17 C0 FF FC 0E "
    "7D A3 08 00 "
    "A2 "
    "54 A5 00 C0 FF FE 00 "
    "B2 "
    "A2"
)

# Disk interrupt descriptor: module 4000, text offset zero.
put(0x304C, bytes.fromhex("00 40 00 00"))

# Interrupt handler module.
put(0x4000, (0xABCDEF).to_bytes(4, "little"))
put(0x4008, (0x5000).to_bytes(4, "little"))

# Interrupted module.
put(0x4100, (0x123456).to_bytes(4, "little"))

# Handler reads WD status to acknowledge INTRQ, then returns.
put(0x5000, bytes.fromhex(
    "CE 18 A8 C0 FF FC 0E "
    "42 00"
))

put(0x1000, program)

commands += [
    "deposit cfg 1",
    "deposit intbase 3000",
    "deposit mod 4100",
    "deposit sb 123456",
    "deposit sp0 9000",
    "deposit psr 0",
    "deposit pc 1000",
    "break 5000",
    "step 100",
    "examine pc",
    "examine ipl",
    "examine sp0",
    "nobreak 5000",
    "step 2",
    "examine pc",
    "examine r0",
    "examine sp0",
    "step 10",
    "examine pc",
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

assert "Breakpoint, PC: 00005000" in output
assert "SP0:\t00008FF8" in output
assert "R0:\t00000050" in output
assert "SP0:\t00009000" in output
assert "IPL:\t00" in output
assert "PC:\t00001021" in output
assert "PC:\t00001022" in output

print("WD restore completion interrupt: PASS")
print("Original disk interrupt vector: PASS")
print("Interrupt priority masking: PASS")
print("Status register interrupt acknowledgement: PASS")
print("Interrupt return and stack restoration: PASS")
print("No repeated interrupt after acknowledgement: PASS")
print("ALL WD INTERRUPT TESTS PASSED")
