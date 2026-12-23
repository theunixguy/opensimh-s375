import subprocess

def test(name, code, r0, r1, psr, result, flags):
    commands = [
        f"deposit {0x1000+i:X} {byte:02X}"
        for i, byte in enumerate(bytes.fromhex(code))
    ]

    commands += [
        f"deposit r0 {r0:X}",
        f"deposit r1 {r1:X}",
        f"deposit psr {psr:X}",
        "deposit pc 1000",
        "step 1",
        "examine pc",
        "examine r1",
        "examine psr",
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
    assert "PC:\t00001002" in output, output
    assert f"R1:\t{result:08X}" in output, output
    assert f"PSR:\t{flags:04X}" in output, output

    print(f"{name}: PASS")


test("ADDCD without incoming carry",
     "53 00", 1, 2, 0, 3, 0)

test("ADDCD incoming carry",
     "53 00", 1, 2, 1, 4, 0)

test("ADDCD unsigned overflow",
     "53 00", 0, 0xffffffff, 1, 0, 1)

test("ADDCD signed overflow",
     "53 00", 0, 0x7fffffff, 1, 0x80000000, 0x20)

test("ADDCD carry propagation",
     "53 00", 0xffffffff, 0xffffffff, 1, 0xffffffff, 1)

test("ADDCB partial register preservation",
     "50 00", 0, 0x123456ff, 1, 0x12345600, 1)

test("ADDCW partial register preservation",
     "51 00", 0, 0x1234ffff, 1, 0x12340000, 1)

test("SUBCD without incoming borrow",
     "73 00", 1, 5, 0, 4, 0)

test("SUBCD incoming borrow",
     "73 00", 1, 5, 1, 3, 0)

test("SUBCD unsigned underflow",
     "73 00", 0, 0, 1, 0xffffffff, 1)

test("SUBCD signed overflow",
     "73 00", 0, 0x80000000, 1, 0x7fffffff, 0x20)

test("SUBCD full-width borrow propagation",
     "73 00", 0xffffffff, 0xffffffff, 1, 0xffffffff, 1)

test("SUBCB partial register preservation",
     "70 00", 0, 0x12345600, 1, 0x123456ff, 1)

test("SUBCW partial register preservation",
     "71 00", 0, 0x12340000, 1, 0x1234ffff, 1)

test("Preservation of unrelated status flags",
     "53 00", 1, 2, 0xC4, 3, 0xC4)

print("ALL CARRY AND BORROW TESTS PASSED")
