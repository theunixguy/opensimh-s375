import subprocess

def test(name, code, source, table, registers,
         expected_registers, expected_data, expected_psr):

    commands = []

    def deposit(address, data):
        for i, byte in enumerate(data):
            commands.append(
                f"deposit {address+i:X} {byte:02X}"
            )

    deposit(0x1000, bytes.fromhex(code))
    deposit(0x2000, source)
    deposit(0x3000, bytes([0xee] * 8))

    for index, value in table.items():
        deposit(0x4000 + index, bytes([value]))

    for reg, value in registers.items():
        commands.append(f"deposit {reg} {value:X}")

    commands += [
        "deposit psr 40",
        "deposit pc 1000",
        "step 1",
        "examine pc",
        "examine psr",
        "examine r0",
        "examine r1",
        "examine r2",
        "examine 3000-3007",
        "exit",
        ""
    ]

    output = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        text=True,
        capture_output=True,
        timeout=10,
        check=True
    ).stdout

    assert "Step expired" in output, output
    assert "PC:\t00001003" in output, output
    assert f"PSR:\t{expected_psr:04X}" in output, output

    for reg, value in expected_registers.items():
        assert f"{reg.upper()}:\t{value:08X}" in output, output

    for i, value in enumerate(expected_data):
        assert f"{0x3000+i:X}:\t{value:02X}" in output, output

    print(f"{name}: PASS")


test(
    "MOVSTB U - original failing instruction",
    "0E 80 06",
    b"ABCD",
    {0x41: 0x61, 0x42: 0x62, 0x43: 0, 0x44: 0x64},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000,
     "r3": 0x4000, "r4": 0},
    {"r0": 2, "r1": 0x2002, "r2": 0x3002},
    bytes.fromhex("61 62 EE EE"),
    0x60
)

test(
    "MOVSB U - conditional termination",
    "0E 00 06",
    b"ABCD", {},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000, "r4": 0x43},
    {"r0": 2, "r1": 0x2002, "r2": 0x3002},
    bytes.fromhex("41 42 EE EE"),
    0x60
)

test(
    "MOVSB W - conditional termination",
    "0E 00 02",
    b"AABC", {},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000, "r4": 0x41},
    {"r0": 2, "r1": 0x2002, "r2": 0x3002},
    bytes.fromhex("41 41 EE EE"),
    0x60
)

test(
    "MOVSB U - count exhaustion",
    "0E 00 06",
    b"ABCD", {},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000, "r4": 0},
    {"r0": 0, "r1": 0x2004, "r2": 0x3004},
    b"ABCD", 0x40
)

test(
    "MOVSB backward",
    "0E 00 01",
    b"ABCD", {},
    {"r0": 4, "r1": 0x2003, "r2": 0x3003, "r4": 0},
    {"r0": 0, "r1": 0x1fff, "r2": 0x2fff},
    b"ABCD", 0x40
)

print("ALL STRING OPTION TESTS PASSED")
