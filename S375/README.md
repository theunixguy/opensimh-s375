# Symmetric 375 Simulator

An OpenSIMH implementation of the Symmetric Computer Systems
s/375 UNIX workstation.

Developed as part of a collaborative Symmetric 375 preservation
project between BitHistory.org and Bogner Systems.

## Getting started

See [SETUP.md](SETUP.md) for build, installation, network
configuration and operating instructions.

The setup script automatically downloads the original
Monitor 1.11 firmware and latest reconstructed SYMMETRIX
system image from the Internet Archive.

    make s375
    ./S375/setup.sh ../system
    cd ../system
    ./start-s375.sh

## Development status — December 28, 2026

The Symmetric 375 simulator runs the original RELEASE 4
SYMMETRIX 4.2 BSD UNIX operating system interactively in
multiuser mode.

The simulator is suitable for historical software exploration
and native UNIX development, but does not yet provide exhaustive
hardware or instruction-level compatibility.

### Implemented and demonstrated

- NS32016 processor and NS32082 memory management.
- NS32081 floating-point arithmetic and context handling.
- Hardware interrupts and system clock.
- Original Monitor 1.11 firmware execution.
- Original UNIX bootstrap and kernel execution.
- WD-compatible floppy and MFM hard disk operation.
- Persistent UNIX filesystem storage.
- Native C compilation, assembly, linking and execution.
- Native software restoration and application execution.
- AMD Am7990 LANCE-compatible Ethernet.
- TCP/IP, ICMP, Telnet and FTP using the original UNIX
  networking subsystem.
- BSD LPD network printing to a modern physical printer.
- All four original serial terminal channels.
- Concurrent interactive terminal sessions through
  standard Open SIMH terminal multiplexer facilities.

### Validation

On December 28, 2026:

- All 55 emulator regression test programs passed.
- The canonical monitor ROM and rescue floppy remained unchanged.
- Compilation from a pristine Git checkout succeeded.
- Installation from a fresh GitHub clone and public
  Internet Archive downloads succeeded.
- The freshly installed UNIX system booted successfully.
- Auxiliary terminal connectivity was demonstrated.

An earlier reconstructed system disk image was also successfully
booted on original Symmetric 375 hardware by Jeremiah Bogner
on December 26, 2026.

### Known limitations

- CPU instruction and exception behavior has not been
  exhaustively validated against original hardware.
- Some historical software requires provisional CPU
  compatibility behavior, documented in SETUP.md.
- Processor and peripheral timing is not cycle-accurate.
- Hard disk geometry is currently fixed.
- SCSI controller support is preliminary.
- Ethernet descriptor chaining is not implemented.
- TAP Ethernet has been validated; other host network
  backends have not been exhaustively tested.
- Full physical serial modem control and timing
  remain unverified.
- The physical parallel printer interface has not been
  validated.
- Historical applications have not been exhaustively tested.

See [CPU-COVERAGE.md](CPU-COVERAGE.md) for detailed processor
implementation and regression coverage.

The remaining sections document historical development milestones
and earlier implementation states. Descriptions of incomplete
functionality in those sections should be interpreted in their
historical context.

## Development goals

1. Establish a working OpenSIMH simulator.
2. Implement and test NS32000 CPU execution.
3. Execute the original Symmetric monitor ROM.
4. Boot historical standalone utilities.
5. Boot recovered Symmetrix UNIX.
6. Support additional original hardware peripherals.

## Provenance and attribution

### Project contributors

- **Garrett S. Meiers ([BitHistory.org](https://bithistory.org/))**:
  simulator development, operating system reconstruction, native
  software restoration, testing and documentation.

- **Jeremiah Bogner ([Bogner Systems](https://bognersystems.com/))**:
  preservation of original Symmetric 375 hardware, firmware and
  historical software media, hardware research, and validation
  of the reconstructed operating system on original hardware.

This simulator was made possible through the collaboration of
both preservation projects.

### Software ancestry

Open SIMH provides the simulator framework, command interface,
terminal multiplexer, Ethernet transport and other shared
simulation facilities.

Open SIMH baseline commit:
`87eb7d5e96f9ce0ee6ac183e20160e5c486b0712`

- [Open SIMH project](https://opensimh.org/)
- [Open SIMH source repository](https://github.com/open-simh/simh)

The NS32016 processor core adapts selected instruction decoding
and execution logic from Patrick Mackinlay's MAME NS32000
implementation into native C.

- Source: `src/devices/cpu/ns32000/ns32000.cpp`
- MAME revision: `cc6ee26353d36ed2342548d78da24f8e84e22adf`
- License: BSD-3-Clause
- [MAME project](https://github.com/mamedev/mame)

The Ethernet controller implementation draws on the Open SIMH
VAX LANCE controller by Matt Burke, which in turn acknowledges
the DEUNA simulator by David T. Hittner.

- Source: `VAX/vax_xs.c` and `VAX/vax_xs.h`
- Open SIMH baseline revision as identified above.
- Original copyright and license notices are retained in
  `s375_en.c`.

### Licensing

New S375 simulator code is provided under the MIT license
(see `LICENSE`).

The adapted NS32016 processor core is provided under the
BSD-3-Clause license (see `LICENSE.ns32016`).

Adapted third-party code retains its original copyright
notices, license conditions and attribution.

Historical firmware, disk images and recovered operating
system software are maintained separately from the simulator
source repository. The simulator source licenses do not
purport to license those historical materials.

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


### Historical kernel compatibility — December 25, 2026

Two recovered Symmetrix UNIX kernel generations now boot
using the original Monitor 1.11 firmware:

- Kernel build 184, July 14, 1986.
- Kernel build 461, June 28, 1987.

Both kernels have been verified to reach multiuser login,
mount their filesystems, and compile and execute native
C programs.

Support for the older kernel includes the historical
secondary DUART physical address at 0xc00000, alongside
the later clock mapping at 0xfff600.

The interrupt status register at 0xfffe00 returns the
eligible interrupt vector, or 0x1f when no interrupt
is pending.

Kernel 184 reports 2048 KiB of memory. Recovered source
identifies a 0x200000 memory-sizing limit. Kernel 461
reports 7232 KiB on the same emulator.

The older software interrupt model is selected with:

    S375_LEGACY_SOFTNET=1

The 1987 interrupt model remains the default.

### Native Ethernet networking — December 25, 2026

A preliminary AMD Am7990 LANCE-compatible Ethernet
controller is implemented at physical address 0x900200.

Implemented features:

- Register address and control/status registers.
- Original driver discovery and CSR3 masking.
- Initialization-block DMA with 24-bit physical addresses.
- Transmit and receive descriptor rings.
- Single-descriptor frame DMA and ownership handling.
- Minimum Ethernet frame padding.
- Ethernet CRC-32 generation and internal loopback.
- Receive and transmit completion status.
- DMA bounds checking and disconnected-backend errors.
- Ethernet hardware interrupt vector 0x12.
- Deferred network software interrupt vector 0x15.

The new controller is implemented in s375_en.c and
s375_en.h and uses OpenSIMH's existing sim_ether backend.

The Makefile identifies s375 as a network-capable simulator,
enabling standard OpenSIMH networking build options.

The tested Linux build advertises PCAP, TAP and SLiRP.
Live Symmetrix networking has been verified through TAP.
PCAP and SLiRP operation remain untested.

Example SIMH configuration:

    load -r ./s375-monitor-1.11.bin
    attach -w wd0 ./s375-system.img
    attach en tap:tap42bsd
    boot cpu

The EN device supports standard SIMH attachment commands:

    show en
    attach en tap:tap42bsd
    detach en

### Historical software network interrupts

Recovered July 1986 source identifies bit 3 as the
software interrupt request and bit 0 as its mask.
The kernel uses needsoft to preserve pending requests
across priority changes.

Examination of original kernel 461 revealed a different
mechanism:

    _setsoftnet at 0x07b2:
        MOVB $0x09,@0xfffe00
        RET 0

    vnet handler at 0x0262:
        MOVB $0x08,@0xfffe00

The corresponding original instruction bytes are:

    07b2: 54 a5 09 c0 ff fe 00 12 00
    0262: 54 a5 08 c0 ff fe 00

The emulator models these commands as setting and
clearing a separate software interrupt request latch.

Ordinary hardware priority changes preserve this latch.

This interpretation restored deferred IP processing
under kernel 461 without modifying the original kernel.

The exact physical hardware revision introducing this
behavior and the underlying circuitry remain unverified.

### Verified live network operation

On December 25, 2026, the original unmodified 1987
Symmetrix UNIX kernel exchanged Ethernet traffic with
a modern Ubuntu Linux host.

Test configuration:

- Linux interface: tap42bsd.
- Linux address: 192.168.242.1/24.
- Symmetrix address: 192.168.242.2/24.
- Original kernel: 4.2 BSD UNIX #461.
- Original firmware: Monitor 1.11.

Verified operation:

- Ethernet hardware discovery.
- Bidirectional packet DMA and Ethernet transfers.
- Successful ARP request and response.
- Successful IPv4 and ICMP communication.
- Five ICMP packets transmitted and five received.
- Zero percent packet loss.
- Average round-trip latency of 1.272 milliseconds.
- TCP connection establishment.
- Original inetd and telnetd operation.
- Successful interactive remote root login.
- Execution of original UNIX utilities over Telnet.

The first live test established working ARP but queued
IP packets without processing them. Examination of
kernel memory identified 38 pending packets in the IP
receive queue and a missing software interrupt request.

Implementation of the later software interrupt latch
resolved this problem.

No replacement TCP/IP stack, modified historical kernel,
or replacement Ethernet driver was required.

### Automatic networking startup

The test installation uses /etc/netaddr to store its
IPv4 address. Its /etc/rc contains:

    #!/bin/sh
    /etc/mount -a
    if test -s /etc/netaddr; then /etc/ifconfig en0 `cat /etc/netaddr` up && /etc/inetd; fi

Original inetd configuration syntax is retained:

    telnet stream tcp nowait /etc/telnetd telnetd

Pseudo-terminal device pairs ttyp0 through ttyp9 and
ptyp0 through ptyp9 use the historical major and minor
device numbers recovered from the original MAKEDEV:

- Terminal slave: character major 4.
- Terminal master: character major 5.
- Minor numbers: 0 through 9.

Automatic Ethernet configuration and inetd startup
were verified after a complete shutdown and restart.

The historical test installation permits passwordless
root login and uses unencrypted Telnet. It must be kept
on a controlled, isolated network.

### Calibrated system clock

The secondary DUART timer now uses OpenSIMH microsecond
event scheduling instead of relying solely on executed
instruction counts.

The timer frequency follows the recovered original
Symmetric clock-driver documentation:

- Crystal: 3.6864 MHz.
- Divider: 16.
- Counter frequency: 230400 Hz.
- Historical reload value: 0x0ee9.

The original login program's nominal 60-second timeout
was measured as 7.448 seconds before the change and
61.600 seconds afterward, including TCP connection
setup and termination.

This provides approximately real-time guest timekeeping.

It is not CPU throttling or cycle-accurate emulation.

Deterministic instruction-based timing remains available
for regression testing:

    S375_TEST_CLOCK_STEPS=1

### Outstanding network limitations

- Complete LANCE descriptor chaining and filtering.
- Verification of MAC address provisioning.
- Live PCAP and SLiRP testing.
- Complete interrupt-controller hardware verification.
- Cycle-accurate CPU and peripheral timing.
- Historical login accounting and userland restoration.
- Live Ethernet traffic under the 1986 kernel.
- Native kernel compilation and installation.

Kernel 461 reported a MAC address of c0:00:00:bf:00:00.
Its origin has not been established and this address
should not be considered a verified physical-machine
Ethernet address.

Kernel 184 passed boot, filesystem, Ethernet discovery
and native C compilation regressions using the older
software interrupt compatibility model.

Live networking under kernel 184 remains unverified.

### Network-enabled system checkpoint

Local checkpoint:

    s375-system-telnetbase.img

SHA-256:

    ab314362f52afd93104ac9909021bd0f6556610ae92d335c5ed63ebedfdb32bb

The historical operating-system disk image and firmware
are not included in this source repository.

Milestone tag: `s375-unix-network-20261225`


### NS32081 floating-point comparison correction — December 28, 2026

An intermittent crash while playing the original BSD Snake game
under SYMMETRIX led to the discovery of incorrect floating-point
comparison condition flags in the NS32016/NS32081 emulation.

The original 54,476-byte core dump and 37,888-byte executable
were examined offline. All 27,648 bytes of executable text
matched the text segment contained in the core dump.

The saved processor state identified the faulting instruction:

    PC:          0x0000129A
    Function:    chase()
    Instruction: REMD -12(FP),R0
    Dividend:    629
    Divisor:     0

Although the shell reported "Virtual time alarm", the saved
kernel stack contained evidence of signal 26. The original
National Semiconductor signal definitions identify signal 26
as SIGDVZ (integer divide by zero), while SIGVTALRM is 30.

A separate native C test verified that virtual interval timers
correctly expired and delivered signal 30.

Further examination of the Snake core dump revealed that the
snake had moved outside the playing area. The chase algorithm
then rejected all possible moves, resulting in a zero total
weight and an integer remainder operation with a zero divisor.

Disassembly of chase() identified floating-point comparisons
that could incorrectly select a prohibited move with zero weight.

A standalone native C regression program reproduced incorrect
comparison behavior independently of Snake:

    0.0 <= 0.0  returned FALSE
    0.0 >  0.0  returned TRUE
    1.0 <= 1.0  returned FALSE
    1.0 >  1.0  returned TRUE

The NS32081 floating-point unit datasheet specifies that CMPf
must set Z for numeric equality, set N for strictly greater
operands, clear L, and treat positive and negative zero as equal.

The emulator was corrected accordingly:

- Set N only when the first operand is strictly greater.
- Set Z using numeric rather than bitwise equality.
- Unconditionally clear L during floating-point comparisons.

Reference:
National Semiconductor NS32081 floating-point unit datasheet,
Section 2.2.3, Comparison.

https://www.tvsat.com.pl/pdf/n/ns32081_nsc.pdf

Validation:

- All existing floating-point arithmetic tests passed.
- All 16 new CMPF and CMPL regression cases passed.
- 51 automated regression suites passed.
- Three argument-dependent suites were not exercised.
- The original native C comparison executable produced correct
  results after deployment of the corrected emulator.
- Snake successfully ran during subsequent interactive testing.

The floating-point comparison defect is confirmed and provides
a plausible explanation for the observed Snake crash. The exact
original gameplay sequence has not been reproduced, and Snake
has not been exhaustively tested.

No modifications to Snake, the historical SYMMETRIX kernel,
or its installed runtime libraries were required.

A verified system disk and emulator checkpoint was created
before deployment of the corrected emulator.


### Four-port serial terminal support — December 28, 2026

The emulator now supports the four serial channels present on
the original Symmetric 375 hardware, using its two Signetics
2681 dual UARTs.

| UNIX device | UART channel | RX vector | TX vector |
|-------------|--------------|-----------|-----------|
| /dev/console | UART0 A | 0x16 | 0x17 |
| /dev/tty1 | UART0 B | 0x18 | 0x19 |
| /dev/tty2 | UART1 A | 0x1a | 0x1b |
| /dev/tty3 | UART1 B | 0x1c | 0x1d |

Register layout and interrupt assignments were derived from
the recovered original Symmetric rs2681.c, rs2681reg.h,
intvec.s and MAKEDEV sources.

The auxiliary serial channels use OpenSIMH's existing TMXR
terminal multiplexer and standard ATTACH/DETACH commands:

    attach tty1 3751
    attach tty2 3752
    attach tty3 3753

Clients may connect using standard Telnet:

    telnet localhost 3751
    telnet localhost 3752
    telnet localhost 3753

Standard SIMH terminal character conversion is supported:

    set tty1 7B
    set tty1 8B

Seven-bit mode is the default. Initial UNIX login banners
contained software-generated parity bits, which were identified
by capturing the transmitted bytes. This was corrected using
SIMH's existing sim_tt_outcvt and sim_tt_inpcvt functions,
rather than modifying the historical UNIX software.

Native SYMMETRIX configuration:

    /etc/mknod /dev/tty1 c 0 1
    /etc/mknod /dev/tty2 c 0 2
    /etc/mknod /dev/tty3 c 0 3

The original console entry was retained in /etc/ttys,
with the following auxiliary terminal entries added:

    1Zconsole
    1ptty1
    1ptty2
    1ptty3

The historical p getty entry selects 9600 baud.

Validation:

- All three auxiliary serial devices attach independently.
- All 27 auxiliary serial regression checks passed.
- TCP character transmission and reception passed.
- All six auxiliary interrupt vector checks passed.
- Seven-bit parity stripping passed.
- Eight-bit transmission and reception passed.
- Existing console interrupt and character-width tests passed.
- Existing system clock regression passed.
- Original UNIX getty and login successfully operated on
  all three auxiliary serial ports simultaneously.
- Interactive shell commands and vi were exercised successfully.

No modifications to the original UNIX kernel, serial driver,
getty or login binaries were required.

The initial implementation assumes local carrier. Precise
baud-rate timing, physical modem-control transitions, carrier
loss and automatic session hangup remain unimplemented or
unverified. Comprehensive serial stress testing remains
outstanding.

Milestone tag: s375-serial-terminals-20261228
