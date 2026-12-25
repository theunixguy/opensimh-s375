#!/usr/bin/env python3
"""S375 LANCE register and initialization DMA regression tests."""

import struct
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"
BASE = 0x900200
INIT_ADDR = 0x123400


class Program:
    def __init__(self):
        self.code = bytearray()
        self.steps = 0

    def emit(self, data):
        self.code.extend(data)
        self.steps += 1

    def write(self, port, value):
        address = BASE + port
        self.emit(
            bytes([0x54, 0xA5, value]) +
            (0xC0000000 | address).to_bytes(4, "big")
        )

    def read(self, port, reg):
        address = BASE + port
        opcode = 0xA814 + (reg << 6)
        self.emit(
            opcode.to_bytes(2, "little") +
            (0xC0000000 | address).to_bytes(4, "big")
        )

    def select(self, reg):
        self.write(2, reg)
        self.write(3, 0)

    def csr(self, reg, value):
        self.select(reg)
        self.write(0, value & 255)
        self.write(1, value >> 8)

    def init(self, addr):
        self.csr(1, addr & 0xffff)
        self.csr(2, addr >> 16)
        self.csr(0, 1)


def run(program, block, expected):
    commands = [
        f"deposit {0x1000+i:X} {byte:02X}"
        for i, byte in enumerate(program.code)
    ]

    commands.extend(
        f"deposit {INIT_ADDR+i:X} {byte:02X}"
        for i, byte in enumerate(block)
    )

    commands += [
        "deposit pc 1000",
        f"step {program.steps}",
        *[f"examine r{i}" for i in range(8)],
        "exit",
        "",
    ]

    output = subprocess.run(
        [str(SIM)],
        input="\n".join(commands),
        text=True,
        capture_output=True,
        timeout=20,
        check=True
    ).stdout

    assert "Step expired" in output, output

    for reg, value in expected.items():
        assert f"R{reg}:\t{value:08X}" in output, output


def init_block(mode=0, rx=0x40002000, tx=0x2800):
    return struct.pack(
        "<H6s8sII",
        mode,
        bytes.fromhex("02 37 50 00 00 01"),
        bytes(8),
        rx,
        tx
    )


p = Program()

# Reset and CSR3 writable-bit mask.
p.csr(0, 4)
p.csr(3, 0xffff)
p.read(0, 0)
p.read(1, 1)

# Initialization block is above 64 KiB, exercising CSR2.
p.init(INIT_ADDR)
p.read(1, 2)
p.read(0, 3)

# Acknowledge IDON and start.
p.csr(0, 0x0100)
p.read(1, 4)
p.csr(0, 0x0042)
p.read(0, 5)

# STOP clears the running state.
p.csr(0, 4)
p.read(0, 6)
p.read(1, 7)

run(p, init_block(), {
    0: 0x07,
    1: 0x00,
    2: 0x01,
    3: 0x81,
    4: 0x00,
    5: 0x73,
    6: 0x04,
    7: 0x00,
})

print("LANCE discovery and CSR3 mask: PASS")
print("24-bit initialization block DMA: PASS")
print("INIT, IDON acknowledgement, START and STOP: PASS")

# A receive-disabled initialization block must affect START.
p = Program()
p.init(INIT_ADDR)
p.csr(0, 0x0100)
p.csr(0, 0x0042)
p.read(0, 0)

run(p, init_block(mode=1), {0: 0x53})

print("Initialization mode controls receiver state: PASS")

# Invalid initialization DMA address must produce MERR.
p = Program()
p.init(0x900000)
p.read(1, 0)

run(p, b"", {0: 0x89})

print("Out-of-RAM initialization DMA rejected: PASS")

# Invalid descriptor ring location must also produce MERR.
p = Program()
p.init(INIT_ADDR)
p.read(1, 0)

run(p, init_block(rx=0x407ffff8), {0: 0x89})

print("Out-of-RAM descriptor ring rejected: PASS")
print("ALL LANCE INITIALIZATION TESTS PASSED")
