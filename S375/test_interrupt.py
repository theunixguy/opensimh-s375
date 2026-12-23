#!/usr/bin/env python3

"""Clock-driven NS32016 interrupt entry and return."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

commands = []

def deposit(address, data):
    commands.extend(
        f"deposit {address+i:X} {byte:02X}"
        for i, byte in enumerate(data)
    )

def longword(address, value):
    deposit(address, value.to_bytes(4, "little"))

def write(port, value):
    return bytes([
        0x54, 0xA5, value,
        0xC0, 0xFF, 0xF6, port
    ])

program = (
    write(8, 0x30) +
    write(10, 0x08) +
    write(12, 0) +
    write(14, 2) +
    bytes.fromhex("14 A8 C0 FF F6 1C") +
    bytes.fromhex("B2 A2")
)

deposit(0x1000, program)

return_pc = 0x1000 + len(program) - 1

# Vectored interrupt descriptor.
longword(0x3000 + 0x11 * 4, 0x4000)

# Handler module table.
longword(0x4000, 0x00ABCDEF)
longword(0x4008, 0x5000)

# Original module static base.
longword(0x4100, 0x00123456)

# Reproduce the original kernel interrupt handler behavior:
# raise IPL, enable CPU interrupts while timer is pending,
# acknowledge timer, lower IPL and return.
deposit(0x5000, bytes.fromhex(
    "54 A5 06 C0 FF FE 00 "
    "7D A3 08 00 "
    "A2 "
    "14 A8 C0 FF F6 1E "
    "54 A5 00 C0 FF FE 00 "
    "42 00"
))

commands += [
    "deposit pc 1000",
    "deposit cfg 1",
    "deposit intbase 3000",
    "deposit mod 4100",
    "deposit sb 123456",
    "deposit sp0 9000",
    "deposit psr 0840",
    "break 5000",
    "step 200",
    "examine pc",
    "examine psr",
    "examine mod",
    "examine sb",
    "examine sp0",
    "examine 8FF8-8FFF",
    "nobreak 5000",
    "step 6",
    "examine pc",
    "examine psr",
    "examine mod",
    "examine sb",
    "examine sp0",
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    capture_output=True,
    text=True,
    timeout=15,
    check=True
).stdout

print(output)

def values(reg):
    return [
        int(v, 16)
        for v in re.findall(
            rf"\b{reg}:\t([0-9A-F]+)", output
        )
    ]

assert values("PC") == [0x5000, return_pc], output
assert values("PSR") == [0x0040, 0x0840]
assert values("MOD") == [0x4000, 0x4100]
assert values("SB") == [0xABCDEF, 0x123456]
assert values("SP0") == [0x8FF8, 0x9000]

memory = {
    int(a, 16): int(v, 16)
    for a, v in re.findall(
        r"([0-9A-F]+):\t([0-9A-F]{2})\b", output
    )
}

frame = bytes(memory[0x8FF8+i] for i in range(8))

assert frame == (
    return_pc.to_bytes(4, "little") +
    bytes.fromhex("00 41 40 08")
), frame

print("WAIT suspension and clock wakeup: PASS")
print("Vectored interrupt descriptor: PASS")
print("Eight-byte interrupt stack frame: PASS")
print("Supervisor interrupt entry: PASS")
print("RETT PC, PSR, MOD, SB and SP restoration: PASS")
print("Hardware IPL prevents recursive interrupts: PASS")
print("ALL INTERRUPT TESTS PASSED")
