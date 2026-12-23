#!/usr/bin/env python3
"""NS32082 address validation tests."""

import subprocess
import re

def check(name, opcode, pte1, pte2, denied, msr=0x50002):
    commands = []

    def put(address, data):
        for i, byte in enumerate(data):
            commands.append(
                f"deposit {address+i:X} {byte:02X}"
            )

    put(0x1000, bytes([0x1E, opcode, 0]))
    put(0xA000, pte1.to_bytes(4, "little"))
    put(0xB024, pte2.to_bytes(4, "little"))
    put(0x6034, bytes([0xAB]))

    commands += [
        "deposit ptb0 C000",
        "deposit ptb1 A000",
        f"deposit msr {msr:X}",
        "deposit cfg 4",
        "deposit r0 1234",
        f"deposit psr {0x40 if denied else 0x60:X}",
        "deposit pc 1000",
        "step 1",
        "examine pc",
        "examine r0",
        "examine psr",
        "examine 6034",
        "exit",
        ""
    ]

    output = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        check=True,
        timeout=10
    ).stdout

    assert "Step expired" in output, output

    expected = {
        "PC": "00001003",
        "R0": "00001234",
        "PSR": "0060" if denied else "0040",
        "6034": "AB",
    }

    for register, value in expected.items():
        assert re.search(
            rf"{register}:\s+{value}\b", output
        ), (name, register, value, output)

    print(f"{name}: PASS")

check("RDVAL user-readable page",
      0x00, 0xB007, 0x6005, False)

check("WRVAL user-writable page",
      0x04, 0xB007, 0x6007, False)

check("WRVAL rejects read-only page",
      0x04, 0xB007, 0x6005, True)

check("RDVAL rejects supervisor-only page",
      0x00, 0xB007, 0x6003, True)

check("WRVAL respects first-level protection",
      0x04, 0xB005, 0x6007, True)

check("RDVAL invalid second-level entry",
      0x00, 0xB007, 0, False)

check("WRVAL invalid second-level entry",
      0x04, 0xB007, 0, False)

check("Validation with translation disabled",
      0x04, 0, 0, False, msr=2)

print("ALL ADDRESS VALIDATION TESTS PASSED")
