#!/usr/bin/env python3
"""Verify MC2681 MR1 transmit character-width selection."""

import subprocess


def test(width):
    program = bytearray()

    def write(reg, value):
        program.extend(bytes.fromhex("54 A5"))
        program.append(value)
        program.extend((0xC0FFF200 + reg * 2).to_bytes(4, "big"))

    write(2, 0x10)                 # Select MR1
    write(0, 0x80 | (width - 5))   # MR1: character width
    write(0, 0x07)                 # MR2: one stop bit
    write(2, 0x04)                 # Enable transmitter

    payload = bytes([0xe1, 0xe2, 0xe3])

    for byte in payload:
        write(3, byte)

    commands = [
        f"deposit {0x1000+i:X} {byte:02X}"
        for i, byte in enumerate(program)
    ]

    commands += [
        "deposit pc 1000",
        "step 7",
        "exit",
        ""
    ]

    output = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands).encode(),
        capture_output=True,
        timeout=10,
        check=True
    ).stdout

    mask = (1 << width) - 1
    expected = bytes(b & mask for b in payload)

    assert expected in output, repr(output)
    assert b"Step expired" in output, repr(output)

    print(f"{width}-bit character transmission: PASS")


for width in range(5, 9):
    test(width)

print("ALL CONSOLE WIDTH TESTS PASSED")
