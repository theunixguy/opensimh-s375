import subprocess
import re

commands = []

def put(addr, data):
    for i, b in enumerate(bytes.fromhex(data)):
        commands.append(f"deposit {addr+i:X} {b:02X}")

# Module descriptor with code base 0x5000.
put(0x2000, "00 00 00 00")
put(0x2008, "00 50 00 00")

# Vectored TX0 interrupt: INTBASE + 0x17 * 4.
put(0x305c, "00 20 00 00")

# Enable transmitter, read ISR, execute NOP.
put(0x1000, "54 A5 04 C0 FF F2 04")
put(0x1007, "CE 18 A8 C0 FF F2 0A")
put(0x100e, "A2")

# Enable dedicated OP6 transmitter-ready interrupt.
# IMR remains zero.
put(0x100f, "54 A5 40 C0 FF F2 1A")
put(0x1016, "A2 A2 A2")

# Reproduce the original kernel's transmitter handler:
# Raise IPL to 2, enable interrupts, execute an instruction,
# disable transmitter, restore IPL and return.
#
# A transmitter modeled at priority 5 recursively interrupts
# this handler when BISPSRW enables interrupts.
put(0x5000,
    "5C A9 C0 FF FE 00 "
    "7D A3 08 00 "
    "A2 "
    "54 A5 08 C0 FF F2 04 "
    "5C A8 C0 FF FE 00 "
    "42 00")

commands += [
    "deposit cfg 5",
    "deposit intbase 3000",
    "deposit mod 2000",
    "deposit sp0 9000",
    "deposit psr 800",
    "deposit pc 1000",
    "step 3",
    "examine pc",
    "examine r0",
    "break 5000",
    "step 10",
    "examine pc",
    "examine sp0",
    "nobreak 5000",
    "step 6",
    "examine pc",
    "examine sp0",
    "step 1",
    "examine pc",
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

print(output)

def values(reg):
    return re.findall(
        rf"(?m)^sim> {reg}:\s+([0-9A-F]+)",
        output
    )

assert values("PC") == [
    "0000100F",
    "00005000",
    "00001016",
    "00001017"
], output

assert values("R0") == ["00000001"], output
assert values("SP0") == [
    "00008FF8", "00009000"
], output

print("Transmit-ready ISR status: PASS")
print("OPCR disabled prevents interrupt: PASS")
print("OP6 enables transmitter interrupt with IMR zero: PASS")
print("Original Symmetric TX interrupt vector: PASS")
print("Transmit disable clears interrupt: PASS")
print("Interrupt return and stack restoration: PASS")
print("Hardware IPL 2 prevents recursive TX interrupts: PASS")
print("ALL CONSOLE INTERRUPT TESTS PASSED")
