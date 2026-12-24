#!/usr/bin/env python3
"""WD1010 read-only protection and single-sector write tests."""

import subprocess
import tempfile
from pathlib import Path

def run(image, writable, transfer):
    program = bytearray()

    def movb(value, address):
        program.extend(bytes.fromhex("54 A5"))
        program.append(value)
        program.extend(address.to_bytes(4, "big"))

    def status(reg):
        program.extend(bytes([0xCE, 0x18 | (reg << 6), 0xA8]))
        program.extend((0xC0FFFC0E).to_bytes(4, "big"))

    # Select drive 3, cylinder 0, head 0, sector 2.
    movb(0x58, 0xC0FFFC0C)
    movb(1,    0xC0FFFC04)
    movb(2,    0xC0FFFC06)
    movb(0,    0xC0FFFC08)
    movb(0,    0xC0FFFC0A)

    movb(0x30, 0xC0FFFC0E)
    status(0)

    steps = 7

    if transfer:
        for byte in payload:
            movb(byte, 0xC0FFFC00)

        status(1)
        program.extend(b'\xa2' * 4096)
        status(2)
        steps += len(payload) + 4098

    commands = [
        f"attach -{'w' if writable else 'r'} wd3 {image}"
    ]

    commands += [
        f"deposit {0x1000+i:X} {byte:02X}"
        for i, byte in enumerate(program)
    ]

    commands += [
        "deposit pc 1000",
        f"step {steps}",
        "examine r0",
        "examine r1",
        "examine r2",
        "exit",
        ""
    ]

    output = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        check=True,
        timeout=30
    ).stdout

    assert "Step expired" in output, output
    return output

payload = bytes((i * 13 + 7) & 255 for i in range(1024))

with tempfile.TemporaryDirectory() as directory:
    image = Path(directory) / "floppy.img"
    original = bytes([0xE5]) * 819200
    image.write_bytes(original)

    output = run(image, False, False)

    assert "R0:\t00000051" in output, output
    assert image.read_bytes() == original

    print("Read-only attachment rejects write command: PASS")
    print("Protected image unchanged: PASS")

    output = run(image, True, True)

    assert "R0:\t00000058" in output, output
    assert "R1:\t000000D0" in output, output
    assert "R2:\t00000050" in output, output

    expected = original[:1024] + payload + original[2048:]

    assert image.read_bytes() == expected

    print("Write command asserts DRQ: PASS")
    print("1024-byte sector transfer: PASS")
    print("DRQ clears and BUSY asserts after complete sector: PASS")
    print("Delayed write completion clears BUSY: PASS")
    print("Correct on-disk sector updated: PASS")
    print("All other sectors unchanged: PASS")

print("ALL WD1010 WRITE TESTS PASSED")
