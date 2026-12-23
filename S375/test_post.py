#!/usr/bin/env python3
"""Extended CPU instructions and provisional POST model tests."""

import subprocess
import tempfile
import sys
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def run(commands):
    result = subprocess.run(
        [str(SIM)],
        input="\n".join(commands + ["exit", ""]),
        capture_output=True,
        text=True,
        check=True,
        timeout=30,
    )
    return result.stdout

def verify(output, expected):
    for register, value in expected.items():
        assert f"{register}:\t{value}" in output, (
            register, value, output
        )

program = bytes.fromhex(
    "CE 18 A0 FF "
    "CE 59 A0 80 00 "
    "4E 81 A0 01 "
    "4E C3 A0 00 "
    "4E 03 A1 FF "
    "0E 0B 02"
)

commands = [
    f"deposit {0x1000+i:X} {byte:02X}"
    for i, byte in enumerate(program)
]

commands += [
    "deposit r0 FFFFFFFF",
    "deposit r1 FFFFFFFF",
    "deposit r2 A5A58001",
    "deposit r3 12345678",
    "deposit r4 00000001",
    "deposit pc 1000",
    "step 6",
    "examine r0",
    "examine r1",
    "examine r2",
    "examine r3",
    "examine r4",
    "examine cfg",
]

verify(run(commands), {
    "R0": "000000FF",
    "R1": "00008000",
    "R2": "A5A50003",
    "R3": "12345678",
    "R4": "80000000",
    "CFG": "00000004",
})

print("MOVZBD and MOVZWD: PASS")
print("Word and doubleword rotations: PASS")
print("Zero and negative rotation counts: PASS")
print("SETCFG: PASS")

with tempfile.TemporaryDirectory(prefix="s375-post-") as tmp:
    rom = Path(tmp) / "synthetic.bin"
    data = bytearray(8192)

    # Synthetic program writes IPL 1, jumps to high ROM,
    # writes IPL 2, then encounters a reserved operand.
    data[:11] = bytes.fromhex(
        "DC A8 C0 7F FE 00 "
        "EA C0 80 00 2A"
    )

    data[0x30:0x38] = bytes.fromhex(
        "DC A9 C0 FF FE 00 5F 98"
    )

    rom.write_bytes(data)

    output = run([
        f"load -r {rom}",
        "deposit 0 A5",
        "boot cpu",
        "examine pc",
        "examine bootmap",
        "examine ipl",
        "examine 0",
    ])

    verify(output, {
        "PC": "00800036",
        "BOOTMAP": "0",
        "IPL": "03",
        "0": "A5",
    })

    assert "S375 IPL display: 01" in output
    assert "S375 IPL display: 03" in output

print("BOOT CPU and provisional ROM overlay: PASS")
print("IPL diagnostic register: PASS")
print("Underlying RAM preserved: PASS")

if len(sys.argv) > 1:
    rom = Path(sys.argv[1]).resolve()
    output = run([
        f"load -r {rom}",
        "deposit bootmap 1",
        "deposit pc 0",
        "break 800104",
        "step 100000",
        "examine pc",
        "examine r1",
        "examine fp",
        "examine sp0",
        "examine intbase",
        "examine cfg",
        "examine bootmap",
        "examine ipl",
    ])

    verify(output, {
        "PC": "00800104",
        "R1": "007FE000",
        "FP": "007FE000",
        "SP0": "007FE000",
        "INTBASE": "008012EC",
        "CFG": "00000004",
        "BOOTMAP": "0",
        "IPL": "03",
    })

    for value in ("01", "02", "03"):
        assert f"S375 IPL display: {value}" in output

    assert "Breakpoint" in output, output
    print("Original Monitor 1.11 RAM and stack POST: PASS")

    output = run([
        f"load -r {rom}",
        "break 80122B",
        "boot cpu",
        "examine pc",
        "examine sp0",
        "examine ipl",
        "examine 10-1F",
    ])

    verify(output, {
        "PC": "0080122B",
        "SP0": "007FDFFC",
        "IPL": "03",
    })

    verify(output, {
        f"{0x10+i:X}": f"{byte:02X}"
        for i, byte in enumerate(rom.read_bytes()[0x10:0x20])
    })

    assert "Breakpoint" in output, output
    print("Original ROM module table copied to RAM: PASS")
    print("Original Monitor 1.11 console initialization reached: PASS")


if len(sys.argv) > 1:
    output = run([
        f"load -r {rom}",
        "break 8002FE",
        "boot cpu",
        "examine pc",
        "step 1",
        "examine ipl",
    ])

    assert "Symmetric 32000 Monitor (1.11)" in output, output
    assert "(autoloading /vmunix, press RESET to halt)" in output, output

    verify(output, {
        "PC": "008002FE",
        "IPL": "04",
    })

    print("Original ROM console banner: PASS")
    print("Original ROM IPL stage 4: PASS")

print("ALL POST TESTS PASSED")
