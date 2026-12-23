from test_string_options import test

test(
    "SKPSB U - actual failing UNIX instruction",
    "0E 0C 06",
    bytes.fromhex("41 42 00 43"),
    {},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000, "r4": 0},
    {"r0": 2, "r1": 0x2002, "r2": 0x3000},
    bytes.fromhex("EE EE EE EE"),
    0x60
)

test(
    "SKPSB U - complete scan",
    "0E 0C 06",
    b"ABCD",
    {},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000, "r4": 0},
    {"r0": 0, "r1": 0x2004, "r2": 0x3000},
    bytes.fromhex("EE EE EE EE"),
    0x40
)

test(
    "SKPSB W - conditional scanning",
    "0E 0C 02",
    b"AABC",
    {},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000, "r4": 0x41},
    {"r0": 2, "r1": 0x2002, "r2": 0x3000},
    bytes.fromhex("EE EE EE EE"),
    0x60
)

test(
    "SKPSW U - word scanning",
    "0E 0D 06",
    bytes.fromhex("01 00 02 00 00 00 03 00"),
    {},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000, "r4": 0},
    {"r0": 2, "r1": 0x2004, "r2": 0x3000},
    bytes.fromhex("EE EE EE EE"),
    0x60
)

test(
    "SKPSD U - doubleword scanning",
    "0E 0F 06",
    bytes.fromhex("01 00 00 00 00 00 00 00"),
    {},
    {"r0": 2, "r1": 0x2000, "r2": 0x3000, "r4": 0},
    {"r0": 1, "r1": 0x2004, "r2": 0x3000},
    bytes.fromhex("EE EE EE EE"),
    0x60
)

test(
    "SKPSB backward until match",
    "0E 0C 07",
    bytes.fromhex("41 00 42 43"),
    {},
    {"r0": 4, "r1": 0x2003, "r2": 0x3000, "r4": 0},
    {"r0": 2, "r1": 0x2001, "r2": 0x3000},
    bytes.fromhex("EE EE EE EE"),
    0x60
)

test(
    "SKPSTB U - translated scanning",
    "0E 8C 06",
    b"ABCD",
    {0x41: 0x61, 0x42: 0x62, 0x43: 0, 0x44: 0x64},
    {"r0": 4, "r1": 0x2000, "r2": 0x3000,
     "r3": 0x4000, "r4": 0},
    {"r0": 2, "r1": 0x2002, "r2": 0x3000},
    bytes.fromhex("EE EE EE EE"),
    0x60
)

print("ALL STRING SCANNING TESTS PASSED")
