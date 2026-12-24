import subprocess
import struct
import re

commands = []

def put(addr, data):
    commands.extend(
        f"deposit {addr+i:X} {b:02X}"
        for i, b in enumerate(data)
    )

def put32(addr, value):
    put(addr, struct.pack("<I", value))

# Original mkfs instruction: MOVDL @0x5580,F0
put(0x1000, bytes.fromhex("3E 03 A8 C0 00 55 80"))

# MOVL F0,@0x5600
put(0x1007, bytes.fromhex("BE 44 05 C0 00 56 00"))

put32(0x5580, (-42) & 0xffffffff)

# UND vector 10 and module descriptor.
put32(0x3028, 0x2000)
put32(0x2000, 0xabcdef)
put32(0x2008, 0x5000)
put32(0x2200, 0x123456)

# Exception handler: SETCFG [I,F,M]; RETT 0
put(0x5000, bytes.fromhex("0E 8B 03 42 00"))

commands += [
    "deposit intbase 3000",
    "deposit mod 2200",
    "deposit sb 123456",
    "deposit sp0 9000",
    "deposit sp1 7000",
    "deposit cfg 5",
    "deposit psr B40",
    "deposit pc 1000",
    "step 1",
    "examine pc,sp0,sp1",
    "examine 8FF8-8FFF",
    "step 2",
    "examine pc,cfg,sp0,psr",
    "step 1",
    "examine pc",

    # Disable FPU again to test Format 11 independently.
    "deposit cfg 5",
    "step 1",
    "examine pc",
    "step 2",
    "examine pc",
    "step 1",
    "examine pc,sp0,sp1",
    "examine 5600-5607",
    "exit",
    ""
]

out = subprocess.run(
    ["BIN/s375"],
    input="\n".join(commands),
    text=True,
    capture_output=True,
    timeout=15,
    check=True
).stdout

print(out)

def values(reg):
    return re.findall(r"\b" + reg + r":\t([0-9A-F]+)", out)

assert values("PC") == [
    "00005000", "00001000", "00001007",
    "00005000", "00001007", "0000100E"
], values("PC")

assert values("SP0") == [
    "00008FF8", "00009000", "00009000"
]

assert values("SP1") == ["00007000", "00007000"]
assert values("CFG") == ["00000007"]
assert values("PSR") == ["0B40"]

for i, b in enumerate(struct.pack("<d", -42.0)):
    assert f"{0x5600+i:X}:\t{b:02X}" in out

print("Disabled FPU raises UND vector 10: PASS")
print("Faulting instruction restarted: PASS")
print("SETCFG enables FPU inside handler: PASS")
print("RETT restores user context: PASS")
print("Format 9 and Format 11 activation: PASS")
print("Signed integer-to-double conversion: PASS")
print("ALL FPU ACTIVATION TESTS PASSED")
