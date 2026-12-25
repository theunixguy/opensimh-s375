# Symmetric 375 Simulator

An OpenSIMH implementation of the Symmetric Computer Systems
s/375 UNIX workstation.

Part of the BitHistory.org Symmetric 375 preservation project.

## Development status

**As of December 23, 2026, the original Symmetrix UNIX operating
system successfully boots and runs interactively under OpenSIMH.**

Implemented and verified:

- Original Monitor 1.11 firmware execution.
- Original primary and secondary UNIX bootstrap execution.
- Original 1987 RELEASE 4 SYMMETRIX kernel initialization.
- NS32016 integer instruction execution and operand addressing.
- NS32082 virtual memory translation and MMU abort exceptions.
- Supervisor calls and user-space memory transfers.
- Initial NS32081 floating-point arithmetic and context handling.
- Hardware interrupts, priority handling, and WAIT.
- Interactive serial console input and output.
- WD1010-compatible floppy reads, writes, and interrupts.
- Interactive UNIX root shell and external program execution.
- Persistent filesystem writes across emulator restarts.

Remaining development includes complete CPU instruction coverage,
accurate timing, authentic monitor command entry, hard disk support,
complete SCSI and Ethernet emulation, and multiuser UNIX validation.

The historical development sections below document earlier stages
of implementation and should be read in that context.

## Development goals

1. Establish a working OpenSIMH simulator.
2. Implement and test NS32000 CPU execution.
3. Execute the original Symmetric monitor ROM.
4. Boot historical standalone utilities.
5. Boot recovered Symmetrix UNIX.
6. Support additional original hardware peripherals.

## Provenance and attribution

OpenSIMH baseline commit:
87eb7d5e96f9ce0ee6ac183e20160e5c486b0712

The MAME NS32000 implementation by Patrick Mackinlay,
licensed under BSD-3-Clause, is a planned reference for CPU
development. Selected instruction decoding and execution logic
has now been adapted from MAME into native C.

Third-party code will retain its original copyright notices,
license terms and source attribution.

Historical ROMs, disk images and recovered proprietary software
are maintained separately from the emulator source repository.

New S375 framework code is provided under the MIT license.
The adapted NS32016 core is licensed under BSD-3-Clause.

## Physical memory

| Address range | Implementation |
|---|---|
| 000000-7FFFFF | Provisional 8 MiB RAM aperture |
| 800000-801FFF | External monitor ROM |
| 802000-FFFFFF | Currently unimplemented |

The monitor ROM base is corroborated by recovered Symmetric
devvm.h source and original monitor disassembly.

The RAM population is provisional. Reset-time address decoding,
device aliases and controller registers remain to be investigated.

Load an externally supplied assembled monitor ROM using:

    sim> load -r /path/to/monitor.bin
    sim> examine 800000-80000f

Only raw 8192-byte ROM images are accepted. Invalid image sizes
do not replace a previously loaded ROM. Normal memory deposits
cannot modify the ROM. Simulator reset preserves RAM and ROM.

### Memory regression testing

    make s375
    python3 S375/test_memory.py

The regression test uses a generated synthetic ROM and requires
no historical firmware.

Both preserved historical monitor revisions were also tested
on 2026-12-23 by reading all 8192 bytes through the simulator
and comparing them against the original assembled ROM images.

| Monitor | Verified bytes | SHA-256 |
|---|---:|---|
| 1.9 | 8192/8192 | 5c64913c5fe8778475734e0a7060e917f79db69fe391c807edd7e129055924e7 |
| 1.11 | 8192/8192 | c32ddd6cbdbe4a65a559c555bb1d681992ef2519d2dba3f95d3a31d55a647cfa |

Both original firmware images remained unchanged.
No historical firmware is distributed in this repository.

## NS32016 processor development

Original hardware: National Semiconductor NS32016D-10,
with an external NS32082 memory management unit.

The initial CPU implementation adapts selected logic from
Patrick Mackinlay's MAME NS32000 implementation:

- Source: src/devices/cpu/ns32000/ns32000.cpp
- Upstream commit: cc6ee26353d36ed2342548d78da24f8e84e22adf
- License: BSD-3-Clause (see LICENSE.ns32016).

Implemented:
- General-purpose and processor register state.
- Single-instruction stepping.
- Instruction fetch using the physical memory interface.
- All 16 conditional branch conditions.
- Signed 7-, 14- and 30-bit displacements.
- LPR with immediate and general-register operands.
- NOP.
- Controlled stop at unsupported instructions.

Testing:

    python3 S375/test_cpu.py
    python3 S375/test_memory.py

On 2026-12-23 the first three instructions of both original
monitor ROM revisions were successfully executed:

| Register or address | Monitor 1.9 | Monitor 1.11 |
|---|---|---|
| MOD | 0010 | 0010 |
| SB | 800FF0 | 80131C |
| Branch destination | 800030 | 800030 |

Execution began at the documented high ROM address 800000.
This was an instruction-execution test, not a hardware reset
or a complete monitor boot.

Instruction timing, interrupt delivery, exception semantics,
MMU translation and reset-time ROM mapping remain incomplete.

## General operand engine

Implemented operand forms include registers, immediates, absolute
addresses, register-relative addresses, frame-relative addresses,
stack-relative addresses, static-base-relative addresses,
PC-relative addresses, memory-indirect operands, external linkage,
scaled indexing and top-of-stack transfers.

Additional instructions: MOV, MOVQ, ADD, ADDQ, SUB, CMP, CMPQ,
ACB, BIC, OR and JUMP.

The operand engine separates instruction immediates from
little-endian memory data and preserves unaffected register bits
during byte and word writes.

Regression testing:

    python3 S375/test_operands.py

Monitor 1.11 now reaches its first diagnostic hardware access
at address 800030. CPU accesses to the confirmed IPL register
at FFFE00 and the inferred early alias at 7FFE00 deliberately
stop until hardware decoding is implemented.

The CPU preserves its register state on failed instructions.
Memory writes that fail partway through a transfer are not yet
transactional. Bus-cycle behavior and hardware exception
semantics remain incomplete.

### Initial power-on diagnostics

Implemented and regression-tested:

- Provisional reset-time ROM overlay and transition to normal memory mapping.
- IPL diagnostic display register.
- NS32016 SETCFG, MOVZBD, MOVZWD and rotation instructions.
- Preservation of underlying RAM during ROM overlay.
- Execution of original Monitor 1.11 RAM sizing and stack initialization.
- Successful progression through IPL diagnostic stages 01, 02 and 03.

Original firmware currently stops at address 0x800104,
at an unimplemented MOVMD instruction.

The reset overlay remains a provisional hardware model.
Complete POST, MMU operation and serial console initialization
have not yet been implemented.

### Firmware execution and subroutine support

Implemented MOVM, SPR, BSR, RET and ADDR instructions,
with dedicated regression tests.

Enabled SIMH execution breakpoints.

Monitor 1.11 now successfully executes its initial POST,
copies its module table into RAM, selects the cold-start
path, and enters console initialization at 0x80122B.

Peripheral emulation is the next development milestone.

### First original firmware console output

Monitor 1.11 successfully executes its startup routines,
initializes the emulated console, transmits its original
monitor banner, and advances the IPL diagnostic display to 4.

This milestone includes:

- NS32016 EXTS, ADJSP and TBIT instructions.
- Preliminary SCN2681A polled serial output.
- Minimal AM7990 LANCE register-selection and CSR3 support.
- Regression tests verifying original ROM output and IPL 4.

The peripheral models remain preliminary. Serial input,
timer timing, interrupts, Ethernet packet processing,
disk controllers and complete MMU operation remain outstanding.

### Original floppy bootstrap

Implemented preliminary read-only WD1010-compatible floppy
support through SIMH device WD3.

Supported geometry:

- 80 cylinders, two heads.
- Five 1024-byte sectors per track.
- 819200-byte raw sector images.

Verified that the original Monitor 1.11 firmware reads the
complete original boot sector through the emulated controller.

All 1024 transferred bytes were independently compared against
the reconstructed rescue floppy. The source image remained
unchanged.

Execution successfully transferred to address zero and began
executing the original bootstrap instructions.

At this stage, limitations included single-sector reads, no writes,
and no hard disk support. Subsequent milestones below document
writable media and hard disk operation.

### Original UNIX secondary bootstrap

On December 23, 2026, the simulator reproduced the original
boot messages observed on Jeremiah Bogner's physical
Symmetric 375 the previous day:

    loading /boot
    7784+1908+29890

    Boot: /vmunix
    151552+22528+63588

The original Monitor 1.11 ROM and reconstructed rescue floppy
were used without modification.

This demonstrates execution of both original bootstrap stages
and reproduction of the UNIX kernel loading values. Complete
kernel payload verification was outstanding at this stage.
Kernel entry and initialization were subsequently achieved.

The development configuration currently depends on provisional
legacy peripheral address aliases, debugger-assisted selection
of floppy drive 3, and experimental noncanonical ADDR handling.
These require further hardware verification.

### Original UNIX kernel initialization

The unmodified Monitor 1.11 ROM and original rescue floppy
successfully load and execute the RELEASE 4 SYMMETRIX kernel.

Verified milestones include:

- Original 4.2BSD UNIX #461 kernel banner.
- NS32082 two-level virtual memory translation.
- Memory sizing matching the original physical machine.
- WD disk and SCSI controller discovery.
- Swap initialization message.
- Secondary DUART clock initialization.
- Initial NS32081 floating-point conversion.
- Execution reaching the UNIX idle WAIT instruction.

Clock timing, SCSI transfers, floating-point support and
MMU exception delivery remain incomplete.

### Interactive UNIX operation — December 23, 2026

The original Monitor 1.11 firmware and reconstructed rescue floppy
successfully boot RELEASE 4 SYMMETRIX to an interactive root shell.

The historical kernel identifies itself as:

    RELEASE 4 SYMMETRIX (copyr. 1986,87) Symmetric Computer Systems HW REV 4.96
    4.2 BSD UNIX #461: Sun Jun 28 11:08:50 PDT 1987
        bill@havoc:/usr/src/sys/S375REV3

Verified interactive operation:

    # echo "Hello"
    Hello
    # ls
    bin          dev          lib          mnt          tmp
    boot         etc          lost+found   stand        vmunix
    # echo "Hello from OpenSIMH in 2026" > /tmp/hello
    # cat /tmp/hello
    Hello from OpenSIMH in 2026
    # ls -l /tmp
    total 1
    -rw-rw-rw-  1 root           28 Jan 25 19:27 hello
    #

The file remained present after synchronizing the filesystem and
restarting the emulator, confirming persistent filesystem writes.

The canonical rescue floppy is the same logical sector image used
to generate the HFE image successfully booted by Jeremiah Bogner
on his original physical Symmetric 375 on December 22, 2026.

The original ROM and canonical rescue floppy remain unchanged.
Interactive write testing was conducted using a separate writable
copy of the rescue image.

Canonical rescue floppy SHA-256:

    c9810b36fa8f2d2d7ac5d51573ff15170b82f85737375a5ebab2e132a2a4cb79

Milestone commit: `a97ab6cb`

Milestone tag: `s375-unix-shell-20261223`

The current boot procedure still uses temporary debugger-assisted
drive selection equivalent to the original monitor command
`b2 0 3`. Authentic manual monitor booting remains outstanding.

This milestone establishes functional interactive UNIX operation,
including user-space program execution and persistent disk I/O.
It does not represent complete hardware emulation.


### Native hard disk operation — December 23, 2026

The original RELEASE 4 SYMMETRIX kernel now supports a writable,
emulated WD1010 hard disk alongside the rescue floppy.

The implemented hard disk geometry matches the original
MiniScribe 6085 system disk:

- 1024 cylinders.
- Eight heads.
- Nine 1024-byte sectors per track.
- 73,728 sectors, totaling 75,497,472 bytes (72 MiB).
- Zero-based hard disk sector addressing.
- One-based floppy sector addressing.
- Explicit writable attachments; read-only protection by default.

The original Symmetric disk-label format and partition geometry
were used to initialize a new hard disk image independently of
the incomplete recovered historical disk images.

Additional emulator improvements:

- WD1010 hard disk sector addressing, reads and writes.
- Delayed write-completion interrupts and controller BUSY status.
- NS32081 lazy floating-point activation through the UND exception.
- NS32016 variable-offset EXT and INS bit-field instructions.
- NS32016 CMPS byte, word and doubleword string comparisons,
  including translated, backward and conditional operations.

Using the original UNIX utilities, a 56.4 MB filesystem was
created on hard disk partition h:

    # /etc/mknod /dev/wd0h b 0 7
    # /etc/mknod /dev/rwd0h c 2 7
    # sync
    # /etc/mkfs /dev/rwd0h 55080 1024 9 8 4096 1024
    /dev/rwd0h:     55080 sectors in 765 cylinders of 8 tracks, 9 sectors
            56.4Mb in 24 cyl groups (32 c/g, 2.36Mb/g, 1024 i/g)

The resulting filesystem passed all five phases of the original
UNIX filesystem consistency checker without reported errors:

    # /etc/fsck -n /dev/rwd0h
    ** /dev/rwd0h (NO WRITE)
    ** Last Mounted on
    ** Phase 1 - Check Blocks and Sizes
    ** Phase 2 - Check Pathnames
    ** Phase 3 - Check Connectivity
    ** Phase 4 - Check Reference Counts
    ** Phase 5 - Check Cyl groups
    2 files, 5 used, 51698 free (6 frags, 12923 blocks)

The filesystem was mounted as /usr, and persistent file storage
was demonstrated:

    # mkdir /usr
    # /etc/mount /dev/wd0h /usr
    # df /dev/wd0h
    Filesystem    kbytes    used   avail capacity  Mounted on
    /dev/wd0h      51703       5   46527     0%    /usr
    # echo "Hello from the Symmetric 375 hard disk" > /usr/hello
    # sync
    # /etc/umount /dev/wd0h
    # /etc/mount /dev/wd0h /usr
    # cat /usr/hello
    Hello from the Symmetric 375 hard disk

This milestone demonstrates native filesystem creation,
validation, mounting, file creation and persistent storage
using the historical operating system and utilities, without
patching the original kernel or utilities.

The WD1010 write-completion delay is provisional rather than
cycle-accurate. Hard disk geometry is currently fixed, and
complete hardware emulation remains outstanding.

Milestone tag: `s375-unix-harddisk-20261223`


### Native C development environment — December 24, 2026

The original RELEASE 4 SYMMETRIX operating system now supports
native C software development using recovered historical
Symmetric development tools.

The original compiler, preprocessor, assembler, linker,
startup object, C runtime library, and headers were installed
on the emulated hard disk mounted as /usr.

Software was transferred using a read-only raw WD disk image
containing a historical-format tar archive, extracted by the
original UNIX tar utility.

Additional emulator development included implementation of
the NS32016 Format 3 indirect JUMP instruction, including
provisional compatibility with the byte-sized encoding
encountered in the recovered Symmetric C compiler.

The original toolchain successfully compiled, linked, and
executed a newly written C program:

    # cc -o hello-c hello.c && ./hello-c
    Hello from the Symmetric 375!

An outdated C library archive timestamp was corrected using
a native C utility, allowing the original linker to use the
existing archive symbol table without warnings.

Further native software development milestones included:

- Compilation of the recovered original ranlib utility.
- Compilation and indexing of the original termcap library.
- Compilation of all 17 recovered math library C source files.
- Creation and indexing of native libtermcap.a and libm.a archives.
- Compilation and linking of the original 1983 BSD Snake game.
- Successful launch of its full-screen terminal interface
  using VT100 terminal capabilities.

These were native builds performed inside the emulated
historical operating system, not cross-compilation on Linux.

No modifications to the original Snake source were required.
The library builds used unprofiled, unoptimized objects.
Complete application behavior and floating-point accuracy
have not yet been exhaustively validated.

The original monitor firmware and canonical rescue floppy
remain unchanged. Recovered software, application source code,
compiled application binaries, and development disk images
are maintained separately from this emulator repository.

Milestone tag: `s375-native-development-20261224`


### Standalone hard disk boot and multiuser operation — December 25, 2026

A self-contained Symmetric UNIX system disk was constructed
using the original 72 MiB MiniScribe 6085 geometry.

The disk contains:

- Partition a: root filesystem.
- Partition b: swap.
- Partition h: /usr filesystem.
- Original eight-sector Winchester bootstrap.
- Original Symmetric disk label and initialized bad-sector tables.

Both filesystems were created and checked using the original
UNIX mkfs and fsck utilities. The development environment was
migrated between disks using the original UNIX tar utility
and native UNIX pipes.

The original Monitor 1.11 firmware successfully boots the
new hard disk directly using the following SIMH configuration:

    load -r ./s375-monitor-1.11.bin
    attach -w wd0 ./s375-system.img
    boot cpu

No rescue floppy, debugger breakpoints, or forced boot register
values are required for this hard disk boot procedure.

The provisional S375_TEST_ADDR_SIZE compatibility setting
remains necessary for the current historical software.

Native C compilation was verified after migration to the
standalone system disk.

Additional recovered UNIX commands and administration utilities
were installed, including the original getty, login, csh,
shutdown, configuration and filesystem utilities.

A minimal startup configuration successfully mounts /usr
from /etc/fstab and permits multiuser console login.

The original login banner is displayed correctly:

    4.2 SYMMETRIX (Amnesiac)

    login:

Initial login output exposed a missing DUART character-width
implementation. The simulator now honors MR1 data-width
selection for five, six, seven and eight data bits on both
transmission and reception.

The historical getty utility generates parity bits in software
and normally switches into RAW mode before flushing its
buffered login prompt. A separate gettytab profile using the
original supported rw capability selects CBREAK mode instead:

    Z|s375console:rw:tc=9600-baud:

The console entry in /etc/ttys is:

    1Zconsole

This resolves the parity-related display corruption without
modifying the original UNIX binaries.

All four DUART transmit character-width regression tests
and the existing console interrupt regression tests pass.

Native multiuser shutdown using the original shutdown
and halt utilities has also been verified.

This milestone does not yet establish complete kernel
self-hosting, network connectivity, or cycle-accurate
serial and disk timing.

The original firmware and canonical rescue floppy remain
unchanged. System disk images and recovered historical
software are maintained separately from this repository.

Milestone tag: `s375-native-multiuser-20261225`
