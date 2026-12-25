#!/usr/bin/env python3

import re
import struct
import subprocess
import zlib

INIT = 0x123400
RXDESC = 0x2000
TXDESC = 0x2800
TXBUF = 0x4000
RXBUF = 0x5000
PORT = 0x900200

FRAME = bytes.fromhex(
    "023750000001"
    "023750000002"
    "0800"
) + bytes(range(20))

PADDED = FRAME.ljust(60, b"\0")

RECEIVED = PADDED + struct.pack(
    "<I", zlib.crc32(PADDED) & 0xffffffff
)

def descriptor(addr, flags, count):
    return struct.pack(
        "<IHH",
        addr | (flags << 24),
        (-count) & 0xffff,
        0
    )

def run_case(mode, rx_owned, tx_addr, expected_regs,
             expected_memory):

    instructions = []

    def write(offset, value):
        instructions.append(
            bytes([0x54, 0xa5, value]) +
            struct.pack(">I", 0xc0000000 | (PORT + offset))
        )

    def read(offset, reg):
        instructions.append(
            struct.pack("<H", 0xa814 | (reg << 6)) +
            struct.pack(">I", 0xc0000000 | (PORT + offset))
        )

    def csr(reg, value):
        write(2, reg)
        write(0, value & 255)
        write(1, value >> 8)

    csr(1, INIT & 0xffff)
    csr(2, INIT >> 16)
    csr(3, 3)

    csr(0, 1)
    csr(0, 0x0100)
    csr(0, 0x0042)

    # Transmit demand, interrupt enable.
    csr(0, 0x0048)

    read(0, 0)
    read(1, 1)

    # Acknowledge receive/transmit events.
    csr(0, 0x0640)

    read(0, 2)
    read(1, 3)

    commands = []

    def deposit(addr, data):
        for offset, value in enumerate(data):
            commands.append(
                f"deposit {addr+offset:X} {value:02X}"
            )

    block = struct.pack(
        "<H6s8sII",
        mode,
        bytes.fromhex("023750000001"),
        bytes(8),
        RXDESC,
        TXDESC
    )

    deposit(INIT, block)

    deposit(RXDESC, descriptor(
        RXBUF, 0x80 if rx_owned else 0, 1600
    ))

    deposit(TXDESC, descriptor(
        tx_addr, 0x83, len(FRAME)
    ))

    deposit(TXBUF, FRAME)
    deposit(RXBUF, bytes([0xa5]) * 80)

    program = b"".join(instructions)
    deposit(0x1000, program)

    commands += [
        "deposit psr 0",
        "deposit pc 1000",
        f"step {len(instructions)}",
        "examine pc",
        "examine r0",
        "examine r1",
        "examine r2",
        "examine r3"
    ]

    for addr, data in expected_memory:
        for i in range(len(data)):
            commands.append(f"examine {addr+i:X}")

    commands.append("exit")

    result = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands) + "\n",
        text=True,
        capture_output=True,
        timeout=15,
        check=True
    )

    output = result.stdout + result.stderr

    try:
        assert "Step expired" in output
        assert "Unsupported instruction" not in output

        pc = re.findall(r"PC:\s+([0-9A-F]+)", output)
        assert int(pc[-1], 16) == 0x1000 + len(program)

        for reg, expected in enumerate(expected_regs):
            found = re.findall(
                rf"R{reg}:\s+([0-9A-F]+)", output
            )
            assert found
            assert int(found[-1], 16) == expected, (
                reg, found[-1], expected
            )

        for addr, data in expected_memory:
            for offset, expected in enumerate(data):
                found = re.findall(
                    rf"(?mi)^(?:sim> )*0*{addr+offset:X}:"
                    r"\s+([0-9A-F]+)",
                    output
                )
                assert found, hex(addr + offset)
                assert int(found[-1], 16) == expected, (
                    hex(addr + offset), found[-1], expected
                )

    except (AssertionError, IndexError):
        print(output)
        raise

run_case(
    mode=0x44,
    rx_owned=True,
    tx_addr=TXBUF,
    expected_regs=[0xf3, 0x06, 0x73, 0x00],
    expected_memory=[
        (TXDESC + 3, bytes([0x03])),
        (TXDESC + 6, bytes(2)),
        (RXDESC + 3, bytes([0x03])),
        (RXDESC + 6, struct.pack("<H", 64)),
        (RXBUF, RECEIVED),
        (RXBUF + 64, bytes([0xa5]) * 16),
    ]
)

print("Transmit DMA and descriptor ownership: PASS")
print("Internal Ethernet loopback: PASS")
print("Receive DMA and descriptor ownership: PASS")
print("Minimum Ethernet frame padding: PASS")
print("Ethernet CRC-32 and message length: PASS")
print("Receive buffer boundary preservation: PASS")
print("TINT/RINT acknowledgement: PASS")

run_case(
    mode=0,
    rx_owned=True,
    tx_addr=TXBUF,
    expected_regs=[0xf3, 0x02, 0x73, 0x00],
    expected_memory=[
        (TXDESC + 3, bytes([0x43])),
        (TXDESC + 6, struct.pack("<H", 0x0800)),
        (RXDESC + 3, bytes([0x80])),
        (RXBUF, bytes([0xa5]) * 80)
    ]
)

print("Disconnected Ethernet reports lost carrier: PASS")

run_case(
    mode=0x44,
    rx_owned=False,
    tx_addr=TXBUF,
    expected_regs=[0xf3, 0x92, 0xf3, 0x90],
    expected_memory=[
        (TXDESC + 3, bytes([0x03])),
        (RXDESC + 3, bytes([0x00])),
        (RXBUF, bytes([0xa5]) * 80)
    ]
)

print("Unavailable receive descriptor reports MISS: PASS")

run_case(
    mode=0x44,
    rx_owned=True,
    tx_addr=0x800000,
    expected_regs=[0xc3, 0x88, 0xc3, 0x88],
    expected_memory=[
        (TXDESC + 3, bytes([0x83])),
        (RXDESC + 3, bytes([0x80])),
        (RXBUF, bytes([0xa5]) * 80)
    ]
)

print("Out-of-RAM transmit DMA rejected: PASS")
print("ALL LANCE PACKET DMA TESTS PASSED")
