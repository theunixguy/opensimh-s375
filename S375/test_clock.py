#!/usr/bin/env python3

"""Secondary DUART counter/timer regression tests."""

import subprocess
import os
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

program = bytearray()
instructions = 0

def emit(data):
    global instructions
    program.extend(data)
    instructions += 1

def write(port, value):
    emit(bytes([
        0x54, 0xA5, value,
        0xC0, 0xFF, 0xF6, port
    ]))

def read(port, reg):
    opcode = 0xA814 + (reg << 6)
    emit(opcode.to_bytes(2, "little") +
         bytes([0xC0, 0xFF, 0xF6, port]))

write(0x08, 0x30)
write(0x0a, 0x08)

read(0x1e, 0)

write(0x0c, 0)
write(0x0e, 2)

read(0x1c, 0)
read(0x0a, 1)

for _ in range(40):
    emit(bytes([0xA2]))

read(0x0a, 2)

read(0x1e, 0)
read(0x0a, 3)

write(0x0c, 0x0e)
write(0x0e, 0xe9)
read(0x1c, 0)

read(0x0c, 4)
read(0x0e, 5)

commands = [
    f"deposit {0x1000+i:X} {byte:02X}"
    for i, byte in enumerate(program)
]

commands += [
    "deposit pc 1000",
    f"step {instructions}",
    *[f"examine r{i}" for i in range(6)],
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    text=True,
    capture_output=True,
    timeout=15,
    env={**os.environ, "S375_TEST_CLOCK_STEPS": "1"},

    check=True
).stdout

print(output)
assert "Step expired" in output, output

expected = [
    ("R1", 0x00, "Counter initially running"),
    ("R2", 0x08, "Counter expiration status"),
    ("R3", 0x00, "Stop counter clears interrupt"),
    ("R4", 0x0E, "Historical reload high byte"),
    ("R5", 0xE9, "Historical reload low byte"),
]

for reg, value, name in expected:
    assert f"{reg}:\t{value:08X}" in output, name
    print(f"{name}: PASS")

print("ALL CLOCK TESTS PASSED")
