#!/usr/bin/env python3

"""Preliminary WD33C93 register and reset tests."""

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

program = bytearray()
instructions = 0

def emit(data):
    global instructions
    program.extend(data)
    instructions += 1

def write(port, value):
    # MOVB immediate, absolute address
    emit(bytes([
        0x54, 0xA5, value,
        0xC0, 0xFF, 0xF0, port
    ]))

def read(port, reg):
    # MOVB absolute address, register
    opcode = 0xA814 + (reg << 6)
    emit(opcode.to_bytes(2, "little") +
         bytes([0xC0, 0xFF, 0xF0, port]))

def select(reg):
    write(0, reg)

# Own ID = 1, extended features enabled.
select(0)
write(2, 0x09)

# Automatically selects the control register.
write(2, 0x55)

select(0)
read(2, 0)
read(2, 1)

# Issue software RESET.
select(0x18)
write(2, 0)

# Verify interrupt pending.
read(0, 2)

# Read completion status.
select(0x17)
read(2, 3)

# Reading status clears interrupt pending.
read(0, 4)

# Own ID survives reset; control register does not.
select(0)
read(2, 5)
read(2, 6)

commands = [
    f"deposit {0x1000+i:X} {byte:02X}"
    for i, byte in enumerate(program)
]

commands += [
    "deposit pc 1000",
    f"step {instructions}",
    *[f"examine r{i}" for i in range(7)],
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    text=True,
    capture_output=True,
    timeout=15,
    check=True
).stdout

print(output)

assert "Step expired" in output, output

expected = [
    ("R0", 0x09, "Own ID register"),
    ("R1", 0x55, "Automatic register increment"),
    ("R2", 0x80, "Reset completion interrupt pending"),
    ("R3", 0x01, "Extended-feature reset status"),
    ("R4", 0x00, "Status read clears interrupt"),
    ("R5", 0x09, "Own ID preserved across reset"),
    ("R6", 0x00, "Control register cleared by reset"),
]

for reg, val, name in expected:
    assert f"{reg}:\t{val:08X}" in output, name
    print(f"{name}: PASS")

print("ALL SCSI REGISTER TESTS PASSED")
