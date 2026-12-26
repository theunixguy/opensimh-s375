# NS32016 / NS32082 / NS32081 Implementation Coverage

Audit started: 2026-12-25

## Objective

Implement and validate the documented processor architecture,
rather than adding instructions only when required by UNIX.

## Reference documentation

- National Semiconductor Series 32000 Data Book, 1986.
- NS32082 technical manual, sections 3.5, 3.6, 3.7, 3.11.
- Original Symmetric UNIX recovered source and binaries.

## NS32082 register coverage

| Register | Selector | Access status | Remaining work |
|---|---|---|---|
| BPR0 | 0x0 | Implemented | Breakpoint detection |
| BPR1 | 0x1 | Implemented | Breakpoint detection |
| MSR | 0xA | Partial | Control/status semantics |
| BCNT | 0xB | Implemented | Event counting |
| PTB0 | 0xC | Implemented | Reserved-bit and translation audit |
| PTB1 | 0xD | Implemented | Reserved-bit and translation audit |
| EIA | 0xF | Partial | Full exception semantics |

BPR0 mask: 0xfcffffff.
BPR1 mask: 0xf8ffffff.
BCNT mask: 0x00ffffff.

Hardware breakpoint generation, breakpoint counter decrement,
and breakpoint enable sequencing remain unimplemented.

The new registers are covered by test_mmu_registers.py.
Implementation status does not imply complete validation.

## Remaining architecture audit

- [ ] Complete MMU register semantics
- [ ] All NS32016 instruction formats
- [ ] All documented addressing modes
- [ ] Integer operand widths and flags
- [ ] Privileged and reserved instruction exceptions
- [ ] Interrupt and trap stack frames
- [ ] Instruction restart after MMU aborts
- [ ] NS32081 floating-point operations
- [ ] Floating-point rounding and exceptions
- [ ] MMU breakpoint behavior
- [ ] Complete regression suite

## Known UNIX failures

Original 1986 rebuilt kernel: swapint panic following
network activity; underlying cause unresolved.

1987 kernel #461: filesystem-related panic during native
utility compilation; underlying cause unresolved.

Both panic handlers encountered unsupported SMR BPR0
instructions before the panic could finish.

Register support must not be mistaken for a fix to the
underlying UNIX panics.


## Instruction decoder inventory

Audited 2026-12-25 against the complete ns32016_core.c
implementation and National Semiconductor NS32016 documentation.

Primary reference:
https://bg-electronics.de/datenblaetter/Schaltkreise/NS32016.pdf

See Section 2.2.3 and Appendix A.

A present decoder does not imply complete architectural
behavior or regression coverage.

| Format | Decoder present | Missing instructions |
|---|---|---|
| 0 | Bcond, BR | None identified |
| 1 | BSR, RET, CXP, RXP, RETT, RETI, SAVE, RESTORE, ENTER, EXIT, NOP, WAIT, SVC | BPT, FLAG, DIA |
| 2 | ADDQ, CMPQ, SPR, Scond, ACB, MOVQ, LPR | None identified |
| 3 | CXPD, BICPSR, JUMP, BISPSR, ADJSP, JSR, CASE | None identified |
| 4 | ADD, CMP, BIC, ADDC, MOV, OR, SUB, ADDR, AND, SUBC, TBIT, XOR | None identified |
| 5 | MOVS, CMPS, SETCFG, SKPS | None identified |
| 6 | ROT, ASH, CBIT, LSH, SBIT, NEG, NOT, ABS, COM, IBIT | CBITI, SBITI, SUBP, ADDP |
| 7 | MOVM, INSS, EXTS, MOVXBW, MOVZBW, MOVZiD, MOVXiD, MUL, DEI, QUO, REM, MOD, DIV | CMPM, MEI |
| 8 | EXT, CVTP, INS, CHECK, FFS, MOVSU, MOVUS | INDEX |
| 9 | MOVif, LFSR, MOVLF, MOVFL, ROUND, TRUNC, SFSR, FLOOR | Numerical exception semantics |
| 10 | Reserved | Architectural UND delivery |
| 11 | Floating-point ADD, MOV, CMP, SUB, NEG, DIV, MUL, ABS | Numerical exception semantics |
| 14 | LMR, SMR, RDVAL, WRVAL | Full MMU semantics |

Custom slave processor instructions require separate hardware
evidence and are not assumed to be part of the Symmetric 375.

## Confirmed decoder gaps

- [ ] BPT
- [ ] FLAG
- [ ] DIA
- [ ] CBITI
- [ ] SBITI
- [ ] ADDP
- [ ] SUBP
- [ ] CMPM
- [ ] MEI
- [ ] INDEX

Each instruction must receive tests covering applicable operand
sizes, flags, register operands and memory operands.

## Additional correctness concerns

- Integer divide-by-zero currently stops the simulator.
- DEI is limited to even/odd register-pair destinations.
- Trace mode currently stops the simulator.
- Many illegal instructions stop rather than trap.
- Privilege violations require architectural exception auditing.
- Multiple memory writes may occur before an instruction faults.
- Restoring CPU state alone does not restore modified memory.
- String and multiple-transfer instructions require restart tests.
- Floating-point exception and rounding support is incomplete.
- Duplicate SKPS and CVTP/FFS decoder sections exist.
- Experimental S375_TEST_ADDR_SIZE behavior needs validation.
- Reserved operand-size encodings require auditing.

## Assembler provenance

The recovered src/bin/as/instrs.as contains VAX instructions.
It must not be treated as an authoritative NS32016 opcode table.
The generated NS32000-specific assembler tables require
separate verification.

## Regression results

2026-12-25:

- MMU breakpoint register access: PASS
- Existing MMU register regression: PASS
- Address translation: PASS
- Address validation: PASS
- User-space memory transfer: PASS

Underlying UNIX panic causes remain unresolved.

### CMPM implementation — 2026-12-25

Implemented CMPMB, CMPMW and CMPMD.

- Format 7, opcode 1.
- Ascending memory comparison.
- First unequal element determines N and L.
- Equal blocks set Z.
- Other processor status flags preserved.
- Source and destination memory preserved.
- Documented maximum block length of 16 bytes.
- Memory access failures propagated to the CPU exception mechanism.

References:

- National Semiconductor GNX Version 4.4 Assembler Reference
  Manual, section 4.3.2, page 4-37.
- Programming the NS32000, Chapter on arrays and records,
  pages 97-98, and Appendix A, page 169.

Regression: S375/test_cmpm.py.

### MEI implementation — 2026-12-25

Implemented MEIB, MEIW and MEID.

- Format 7, opcode 9.
- Full unsigned double-width product.
- Register-pair destinations.
- Little-endian memory destinations.
- Preservation of unused register bits.
- Stack source and preallocated stack destination support.
- Processor status flags preserved.
- Odd destination registers rejected as undocumented operands.

References:

- National Semiconductor NS32016 datasheet, Appendix A.
- Programming the NS32000, pages 40-41 and 96-97.

Regression: S375/test_mei.py.

Undocumented odd-register behavior and memory-write restart
semantics remain subjects for architectural verification.

### INDEX implementation — 2026-12-25

Implemented INDEXB, INDEXW and INDEXD.

- Format 8, opcode 4.
- Recursive multidimensional array index calculation.
- Full 32-bit accumulator regardless of operand size.
- Unsigned, zero-extended length and index operands.
- Immediate, register, memory and stack operands.
- Modulo 2^32 arithmetic.
- Processor status flags preserved.

References:

- National Semiconductor NS32016 datasheet, Appendix A.
- GNX Version 4.4 Assembler Reference Manual, section 5.11.
- Programming the NS32000, pages 89-90 and 175.

Regression: S375/test_index.py.

### Packed decimal arithmetic — 2026-12-25

Implemented ADDPB, ADDPW, ADDPD, SUBPB, SUBPW and SUBPD.

- Format 6, ADDP opcode 15 and SUBP opcode 11.
- Two unsigned decimal digits per byte.
- Incoming carry and borrow supported.
- Decimal carry and borrow propagated between digits.
- Multiple-precision arithmetic through PSR_C.
- PSR_F cleared after successful arithmetic.
- Other processor status flags preserved.
- Partial register and memory boundaries preserved.
- Stack operands supported.

References:

- National Semiconductor NS32016 datasheet, Appendix A.
- GNX Version 4.4 Assembler Reference Manual,
  section 5.10, page 5-18.
- Programming the NS32000, Appendix A.

Regression: S375/test_bcd.py.

Behavior for invalid packed decimal digits remains
unverified. Such operands currently stop execution rather
than producing an assumed hardware result.

### Interlocked bit instructions — 2026-12-25

Implemented CBITIB, CBITIW, CBITID, SBITIB, SBITIW and SBITID.

- Format 6, CBITI opcode 3 and SBITI opcode 7.
- Original bit value returned in PSR_F.
- Other processor flags preserved.
- Full-width register bit operations.
- Signed memory bit offsets.
- Adjacent memory preserved.
- Semaphore acquisition and release.

The existing single-CPU execution model performs the
read-modify-write sequence within one emulated instruction.

External ILO signaling, shared-bus arbitration and
multiprocessor interlocking are not modeled.

References:

- National Semiconductor NS32016 datasheet, Appendix A.
- National Semiconductor GNX V4.4 C compiler reference,
  section 8.2.1.
- Programming the NS32000, page 149.

Regression: S375/test_interlocked_bits.py.

### Breakpoint, flag and diagnostic instructions — 2026-12-25

Implemented BPT, FLAG and DIA.

- BPT: opcode F2, exception vector 8.
- FLAG: opcode D2, exception vector 7 when PSR_F is set.
- FLAG with F clear advances to the next instruction.
- DIA: opcode C2, repeatedly executes at its own PC.
- Breakpoint and flag traps preserve the trapping PC.
- Supervisor exception stack and module selection.
- User-mode exception entry and RETT state restoration.

References:

- National Semiconductor NS32016 datasheet,
  sections 3.8 and 3.8.7.2, Appendix A.
- GNX Version 4.4 Assembler Reference Manual,
  page 5-23.
- Programming the NS32000, Appendix A.

Regression: S375/test_diagnostic.py.

Hardware diagnostic bus timing and interrupt arrival
during DIA remain subjects for further validation.

## Base instruction coverage milestone — 2026-12-25

All ten previously identified missing NS32016 base
instruction families have been implemented and tested:

| Instruction family | Status |
|---|---|
| CMPM | Passed |
| MEI | Passed |
| INDEX | Passed |
| ADDP | Passed |
| SUBP | Passed |
| CBITI | Passed |
| SBITI | Passed |
| BPT | Passed |
| FLAG | Passed |
| DIA | Passed |

Additional NS32082 register support:

- BPR0
- BPR1
- BCNT

### Comprehensive regression results

- Regression suites executed: 40
- Successful suites: 40
- Failed suites: 0
- Compiler: GCC 13.3.0
- OpenSIMH networking enabled

Regression coverage includes integer arithmetic, addressing
modes, control flow, strings, bitfields, packed decimal,
exception handling, MMU translation, floating-point
operations, clock, console, Ethernet, SCSI and WD1010.

All newly implemented instruction families passed their
dedicated regression tests.

This milestone supersedes the missing-instruction status
in the initial decoder inventory.

### Remaining architectural work

- Instruction restart and partial memory-write semantics.
- Undefined and illegal instruction exceptions.
- Integer divide-by-zero exceptions.
- Processor trace exceptions.
- MMU breakpoint enforcement.
- Floating-point exceptional conditions.
- Cycle timing and physical bus signaling.
- Investigation of the original UNIX filesystem panic.

Completing the base instruction decoder inventory does
not establish complete NS32016 hardware conformance.

Original UNIX kernels, firmware and disk images were not
modified during this development milestone.

### Architectural divide-by-zero exceptions — 2026-12-25

Implemented NS32016 DVZ exception vector 6 for all byte,
word and doubleword forms of DIV, MOD, QUO, REM and DEI.

Validation:
- 30 register-operand tests in supervisor and user modes.
- 10 stack-operand tests in supervisor and user modes.
- Original PC, PSR, MOD and register preservation.
- Supervisor exception stack construction.
- Stack operand rollback.
- RETT and successful instruction retry.
- Diagnostic, supervisor call, MMU abort and MEI regressions.

All 40 new test cases and four related suites passed.

Reference: National Semiconductor NS32016 documentation,
sections 3.8 and 3.8.7.2.

Remaining limitations include extended division destination
modes, quotient overflow and general MMU restartability.

### Architectural illegal operation exceptions — 2026-12-25

Implemented ILL exception vector 4 for privileged instructions
attempted in user mode:

- RETT and RETI.
- SETCFG.
- Protected LPR and SPR register accesses.
- BISPSRW and BICPSRW.
- LMR, SMR, RDVAL and WRVAL.
- MOVSU and MOVUS, all operand widths.

Recognized MMU instructions issued with CFG.M disabled now
generate UND exception vector 10.

Privilege checks precede operand access for protected
processor-register operations.

Validation:
- 32 privilege violation test cases.
- 4 disabled-MMU exception test cases.
- 4 legitimate user-mode operation test cases.
- All six related regression suites passed.

Reference:
- NS32016 documentation, Table 2-2 and section 3.8.7.2.
- NS32082 documentation, section 3.11.

Unimplemented instructions retain diagnostic simulator stops.
Custom slave instructions remain outside current coverage.

### Architectural processor trace exceptions — 2026-12-25

Implemented NS32016 TRC exception vector 9.

- PSR.T is copied into PSR.P at instruction start.
- Pending trace exceptions are delivered at instruction boundaries.
- Trace frames preserve the next instruction address.
- Higher-priority interrupts retain precedence over trace traps.
- Synchronous exceptions preserve pending trace state.
- ABT and TRC exception frames clear pending trace state.
- RETT and RETI restore saved trace state.

All 11 targeted regression cases passed, including:

- Supervisor and user-mode tracing.
- Consecutive instruction tracing.
- Register modification and branch destination preservation.
- Trace enable and disable behavior.
- Pending trace without trace enable.
- SVC and hardware interrupt precedence.
- Deferred tracing across WAIT and interrupt return.

All seven related regression suites passed.

Reference: National Semiconductor NS32016 documentation,
sections 3.8.5, 3.8.6 and 3.8.7.

Trace entry is accounted for as a separate simulator execution
step. MMU fault interactions and interrupted string instruction
restartability require further validation.

### MMU read-modify-write restartability

Implemented a dedicated RMW operand access interface for standard
Format 2 and Format 4 integer instructions.

The complete destination operand is translated with write permissions
before its contents are read. This prevents partial destination writes
when an operand crosses into a protected or nonresident page.

Affected instruction families:

- ADD, ADDC, SUB, SUBC
- ADDQ and ACB
- AND, OR, XOR and BIC

Regression testing reproduced a cross-page ADDD corruption defect
before implementation and verified its correction afterward.

Validated:

- First-page write protection
- Second-page write protection
- Second-page nonresident fault
- Destination preservation across MMU abort
- Successful instruction restart after page-table repair
- Faulting PC and PSR preservation
- Deferred processor trace following successful restart

All eight associated regression suites also passed.

Extended arithmetic, bit-field operations, floating-point operations,
multi-write instruction restartability, and precise MMU reference and
modified-bit timing remain subject to further validation.

### Extended arithmetic restartability

Extended the dedicated RMW access mechanism to Format 6
and Format 7 single-width arithmetic instructions:

- ROT, ASH, LSH
- ADDP, SUBP
- MUL, QUO, REM, MOD, DIV

Expanded test_restart_rmw.py to 44 scenarios covering
11 doubleword instruction mnemonics.

All scenarios verified destination preservation, MMU
abort recovery, instruction restart, and faulting
PC/PSR preservation.

All 11 traced scenarios verified deferred trace delivery
following successful instruction restart.

Seven related regression suites passed without regression.

Extended-width MEI/DEI destinations, bit-field operations,
string operations, and floating-point memory operations
require separate restartability validation.

### Bit manipulation and bit-field restartability

Extended MMU write-permission destination reads to:

- CBIT, SBIT and IBIT
- Interlocked CBITI and SBITI
- FFS
- INSS and variable-offset INS

Bit modification instructions use byte-wide RMW access
regardless of the encoded bit-offset operand width.

Read-only bit tests and field extraction retain their
existing read access semantics.

Added 14 restartability scenarios exercising INSSD,
INSD, FFSD and SBITD across protected and nonresident
memory pages.

All 58 accumulated RMW restartability scenarios passed.
All six related regression suites passed, including
interlocked semaphore acquisition and release.

Existing bit-field width limitations remain unchanged.

### Extended-width arithmetic restartability

Extended the RMW bus interface to support independent read
and write widths, including eight-byte destinations.

MEIB, MEIW and MEID now validate the complete extended
destination while reading only the original multiplicand.

Corrected MEI memory write ordering to store the high half
before the low half, as documented in the NS32016 datasheet,
section 3.4.3.3.

Added memory destination support for DEIB, DEIW and DEID.
The lower half receives the remainder and the upper half
receives the quotient.

Existing register-pair and stack-source behavior is retained.

Added 24 restartability scenarios covering all three MEI
and DEI operand widths.

All 82 accumulated RMW restartability scenarios passed.
All eleven related regression suites passed.

Full-destination prevalidation is an emulator implementation
choice rather than a cycle-accurate bus transaction model.

Oversized DEI quotient handling remains unchanged.
Memory-specific divide-by-zero and stack-destination fault
cases remain subject to additional validation.

## String instruction restartability

Implemented MMU abort restartability for MOVS, MOVST,
CMPS, CMPST, SKPS and SKPST.

- Preserve completed string progress in R0, R1 and R2.
- Resume execution at the faulting string element.
- Validate the complete destination element before writing.
- Preserve architectural exception PC and PSR.
- Defer processor tracing until successful completion.
- Support forward, backward and translated string operations.
- Consolidate duplicate string instruction implementations.

Validation:
- 13 string restartability scenarios passed.
- 82 existing RMW restartability scenarios passed.
- All 10 accompanying regression suites passed.

Remaining limitations:
- Hardware interrupt recognition between individual string
  elements is not yet implemented.
- Multiple-transfer and procedure-stack restartability
  require separate validation.
- Physical hardware equivalence remains unverified.

## Multiple-transfer instruction restartability

Implemented MMU restartability for MOVMB, MOVMW and MOVMD.
Validated existing CMPMB, CMPMW and CMPMD restart behavior.

- Buffer complete MOVM source blocks before writing.
- Validate all destination elements before modifying memory.
- Prevent partial destination writes caused by MMU aborts.
- Enforce the documented 16-byte maximum block size.
- Support canonical CMPM displacement encoding.
- Preserve registers and architectural exception frames.
- Restart CMPM comparisons from the first element.
- Preserve CMPM early termination behavior.
- Defer processor tracing until successful completion.

Validation:
- 22 multiple-transfer restartability scenarios passed.
- All 10 accompanying regression suites passed.
- Total restartability coverage: 117 scenarios.

Remaining limitations:
- Previously accepted noncanonical length encodings remain
  supported within the documented block size.
- Complete block buffering and destination prevalidation
  are functional approximations of physical bus behavior.
- Physical hardware equivalence remains unverified.

## Stack and procedure frame restartability

Implemented MMU restartability for SAVE and ENTER.
Validated existing RESTORE and EXIT rollback behavior.

- Validate all SAVE register destinations before writing.
- Validate ENTER frame pointer and register destinations
  before modifying memory.
- Preserve uninitialized local storage semantics.
- Preserve sparse and empty register-list behavior.
- Verify supervisor and user stack selection.
- Preserve registers, frame pointer and stack pointers
  during MMU aborts.
- Distinguish legitimate exception-frame writes from
  partial instruction writes.
- Defer processor tracing until successful completion.

Validation:
- 20 stack restartability scenarios passed.
- All 11 accompanying regression suites passed.
- Total restartability coverage: 137 scenarios.

Remaining limitations:
- Stack-write prevalidation is a functional approximation
  of physical bus behavior.
- Procedure calls, procedure returns and exception entry
  require separate restartability validation.
- Physical hardware equivalence remains unverified.

## Procedure call and return restartability

Implemented MMU restartability for BSR, JSR, CXP and CXPD.
Validated existing RET and RXP rollback behavior.

- Validate complete local procedure return-address writes.
- Validate complete external procedure stack frames.
- Prevent partial stack-frame writes during MMU aborts.
- Preserve existing reserved MOD-slot behavior.
- Validate indirect procedure address resolution.
- Validate external procedure descriptor page faults.
- Validate module-table access faults.
- Preserve PC, SP, FP, MOD, SB and general registers
  across aborted procedure instructions.
- Verify procedure parameter stack adjustments.
- Defer processor tracing until successful completion.

Validation:
- 23 procedure restartability scenarios passed.
- All 12 accompanying regression suites passed.
- Total restartability coverage: 160 scenarios.

Remaining limitations:
- Complete stack-frame prevalidation is a functional
  approximation of physical bus behavior.
- RETT, RETI and exception-entry restartability require
  separate validation.
- Physical hardware equivalence remains unverified.

### Stage 6C: Exception entry and return restartability

Implemented supervisor exception-frame prevalidation and
restartability improvements for architectural exception entry,
RETT and RETI.

Validated behavior:

- Cross-page exception return frames.
- Faults while restoring PC, MOD and PSR.
- Faults while accessing restored module descriptors.
- RETT supervisor stack parameter adjustment.
- Alternate stack rollback.
- RETI restoration of pending processor trace.
- Exception vector and module descriptor faults.
- Supervisor exception-stack write protection.
- Preservation of MMU abort diagnostics.
- Controlled termination when MMU abort entry itself faults.
- Successful instruction retry following page-table repair.

Exception entry validates the complete supervisor stack frame
and resolves the handler descriptor before modifying stack memory.

This is a functional implementation of MMU restartability,
not a cycle-accurate reproduction of the NS32016/NS32082 bus.

Exact hardware double-abort behavior, RETI external interrupt
acknowledgement cycles and rollback of arbitrary MMIO side
effects remain outside the validated implementation.

Regression results:

- 17 new exception restartability scenarios passed.
- 17 existing regression suites passed.
- 177 cumulative MMU restartability scenarios passed.

## Comprehensive regression -- December 26, 2026

- Clean simulator rebuild: PASS.
- Regression suites executed: 51.
- Regression suites passed: 51.
- Regression suites failed: 0.
- Cumulative MMU restartability scenarios: 177.

Live SYMMETRIX UNIX validation remains the next milestone.
