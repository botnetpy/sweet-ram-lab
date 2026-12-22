# AArch64 CPU snapshot decoder

[`sweet_cpu_facts`](facts.h) interprets three supplied ID register values from one CPU. It performs no register reads, firmware calls, device access or memory mapping. The caller must identify the source of the readings, keep the snapshot stable, use a distinct result object and mark only observed registers as available. A record from one core says nothing about the other cores. A hypervisor or operating system may filter the values.

## Reading the result

Compare every state explicitly. Unknown, conflicting, invalid and reserved fields cannot establish support. A missing ISAR register makes both authentication groups unknown. Supplying both ISAR values as zero instead reports both features absent. Unrecognized availability flags invalidate the record. There is no boot authorization or Apple compatibility result.

| Register | Fields interpreted |
|---|---|
| [ID_AA64ISAR1_EL1](https://support.arm.com/documentation/ddi0601/2023-06/AArch64-Registers/ID-AA64ISAR1-EL1--AArch64-Instruction-Set-Attribute-Register-1) | APA [7:4] and API [11:8] describe address authentication. GPA [27:24] and GPI [31:28] describe generic authentication. |
| [ID_AA64ISAR2_EL1](https://support.arm.com/documentation/ddi0601/2024-03/AArch64-Registers/ID-AA64ISAR2-EL1--AArch64-Instruction-Set-Attribute-Register-2) | APA3 [15:12] and GPA3 [11:8] add the QARMA3 selections for those groups. |
| [ID_AA64MMFR0_EL1](https://support.arm.com/documentation/ddi0601/2026-06/AArch64-Registers/ID-AA64MMFR0-EL1--AArch64-Memory-Model-Feature-Register-0) | PARange [3:0] gives the physical address width. Stage 1 TGran16 [23:20] reports 16 KiB granule support. This decoder ignores the separate stage 2 field. |

The decoder follows the [Linux 6.18 authentication encodings](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/tools/sysreg#L1927-L2036) and [memory encodings](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/tools/sysreg#L2127-L2157). Each authentication group permits one active field. Reserved encodings take precedence over conflicts. The two groups are reported independently. An implementation-defined algorithm conveys no vendor identity. The decoder checks the union of known encodings, without inferring an architectural revision.

`required_end` is the highest required physical byte address plus one. The caller must check its own arithmetic for overflow. Zero invalidates both bound checks. Equality with the exclusive limit fits. `end_fits_pa` compares against the reported PA width. `end_fits_16k` also limits the output to 48 bits for the base 16 KiB granule or 52 bits for the extended encoding. This is an upper bound for 64-bit descriptors. Active translation controls, working page tables, RAM ownership, firmware reservations and XNU's own narrower limits require independent verification.

## Why both authentication groups matter

The pinned XNU uses [thread identifiers](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/arm/thread.h#L175-L181) for [pointer signing](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/arm64/status.c#L630-L645). It separately uses [generic authentication for saved thread state](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/arm64/machine_routines_asm.s#L1787-L1817). CPU feature fields alone cannot justify declaring Apple PAC support. Secure key management, protected state transitions and the required monitor services each need their own evidence.

The [host test](test_facts.c) covers all 4,096 field triples for each authentication group, all 256 PA and granule combinations, missing and invalid inputs, unrelated bits, stale output, exclusive bounds and extreme values. All inputs are synthetic.
