#!/usr/bin/env python3
"""NS32016 block transfers, processor registers and subroutines."""

import subprocess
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

def deposit(address, data):
    return [
        f"deposit {address+i:X} {byte:02X}"
        for i, byte in enumerate(data)
    ]

def verify(output, expected):
    for name, value in expected.items():
        assert f"{name}:\t{value}" in output, (
            name, value, output
        )

# MOVMD @0x500,@0x600,4
data = bytes.fromhex(
    "11 22 33 44 55 66 77 88 99 AA BB CC DD EE FF 00"
)

output = run(
    deposit(0x500, data) +
    deposit(0x1000, bytes.fromhex("CE 43 AD 85 00 86 00 0C")) +
    [
        "deposit pc 1000",
        "step 1",
        "examine pc",
        "examine 600-60F",
    ]
)

verify(output, {"PC": "00001008"})
verify(output, {
    f"{0x600+i:X}": f"{byte:02X}"
    for i, byte in enumerate(data)
})
print("MOVMD four-doubleword memory transfer: PASS")

# Read both stack pointers using SPRD and PSR selection.
output = run(
    deposit(0x1000, bytes.fromhex(
        "AF 04 ED A6 02 00 AF 0C ED A6 00 00"
    )) +
    [
        "deposit sp0 900",
        "deposit sp1 A00",
        "deposit pc 1000",
        "step 4",
        "examine pc",
        "examine r0",
        "examine r1",
        "examine psr",
    ]
)

verify(output, {
    "PC": "0000100C",
    "R0": "00000900",
    "R1": "00000A00",
    "PSR": "0000",
})
print("SPRD and alternate stack selection: PASS")

# BSR to 0x1010, followed by RET 4.
output = run(
    deposit(0x1000, bytes.fromhex("02 10")) +
    deposit(0x1010, bytes.fromhex("12 04")) +
    [
        "deposit sp0 900",
        "deposit pc 1000",
        "step 1",
        "examine pc",
        "examine sp0",
        "examine 8FC-8FF",
        "step 1",
        "examine pc",
        "examine sp0",
    ]
)

verify(output, {
    "8FC": "02",
    "8FD": "10",
    "8FE": "00",
    "8FF": "00",
})

assert output.count("PC:\t00001010") == 1, output
assert output.count("PC:\t00001002") == 1, output
assert output.count("SP0:\t000008FC") == 1, output
assert output.count("SP0:\t00000904") == 1, output

print("BSR return address and RET stack adjustment: PASS")

# ADDR @0x600,R2 followed by ADDR @0x600,TOS.
output = run(
    deposit(0x1000, bytes.fromhex(
        "A7 A8 86 00 E7 AD 86 00"
    )) +
    [
        "deposit 600 FF",
        "deposit sp0 900",
        "deposit pc 1000",
        "step 2",
        "examine pc",
        "examine r2",
        "examine sp0",
        "examine 8FC-8FF",
    ]
)

verify(output, {
    "PC": "00001008",
    "R2": "00000600",
    "SP0": "000008FC",
    "8FC": "00",
    "8FD": "06",
    "8FE": "00",
    "8FF": "00",
})
print("ADDR effective address and stack destination: PASS")


# Short bit-field extraction, including full-width masks.
output = run(
    deposit(0x1000, bytes.fromhex(
        "CE 4F 00 A1 CE 8F 00 1F"
    )) +
    [
        "deposit r0 80000040",
        "deposit pc 1000",
        "step 2",
        "examine r1",
        "examine r2",
    ]
)

verify(output, {
    "R1": "00000002",
    "R2": "80000040",
})
print("EXTSD bit-field extraction: PASS")

# Positive and negative adjustments.
output = run(
    deposit(0x1000, bytes.fromhex(
        "7C A5 04 7C A5 FC"
    )) +
    [
        "deposit sp0 900",
        "deposit pc 1000",
        "step 1",
        "examine sp0",
        "step 1",
        "examine sp0",
    ]
)

verify(output, {"SP0": "000008FC"})
verify(output, {"SP0": "00000900"})
print("ADJSP signed stack adjustments: PASS")

# Register bit-string tests.
output = run(
    deposit(0x1000, bytes.fromhex(
        "B4 A0 1F B4 A0 00"
    )) +
    [
        "deposit r2 80000040",
        "deposit psr 41",
        "deposit pc 1000",
        "step 1",
        "examine psr",
        "step 1",
        "examine psr",
    ]
)

verify(output, {"PSR": "0061"})
verify(output, {"PSR": "0041"})
print("TBIT register bit testing: PASS")

# Signed memory bit offset: -1 refers to bit 7
# of the preceding byte.
output = run(
    deposit(0x1000, bytes.fromhex(
        "74 A5 FF 86 00"
    )) +
    [
        "deposit 5FF 80",
        "deposit pc 1000",
        "step 1",
        "examine psr",
    ]
)

verify(output, {"PSR": "0020"})
print("TBIT negative memory bit offset: PASS")


# LMR MSR,2; SMR MSR,R0; attempt unsupported translation.
output = run(
    deposit(0x1000, bytes.fromhex(
        "1E 0B A5 00 00 00 02 "
        "1E 0F 05 "
        "1E 0B A5 00 02 00 00"
    )) +
    [
        "deposit cfg 4",
        "deposit pc 1000",
        "step 2",
        "examine r0",
        "examine msr",
        "step 1",
        "examine pc",
        "examine msr",
    ]
)

verify(output, {
    "R0": "00000002",
    "MSR": "00000002",
    "PC": "0000100A",
})

assert "Instruction or CPU feature not implemented" in output
assert output.count("MSR:" + chr(9) + "00000002") == 2

print("LMR/SMR disabled MMU register access: PASS")
print("Unsupported MMU translation rejected: PASS")


output = run(
    deposit(0x1000, bytes.fromhex(
        "4E 04 A0 03 "
        "4E 47 A0 F8 "
        "4E 85 A0 F0 "
        "4E C7 A0 20"
    )) +
    [
        "deposit r0 123456E1",
        "deposit r1 80001234",
        "deposit r2 12348000",
        "deposit r3 FFFFFFFF",
        "deposit pc 1000",
        "step 4",
        "examine r0",
        "examine r1",
        "examine r2",
        "examine r3",
    ]
)

verify(output, {
    "R0": "12345608",
    "R1": "FF800012",
    "R2": "1234FFFF",
    "R3": "00000000",
})

print("ASH byte, word and doubleword shifts: PASS")
print("ASH signed right shift and oversized counts: PASS")

print("ALL CONTROL TESTS PASSED")
