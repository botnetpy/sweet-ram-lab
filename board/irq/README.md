# SM7150 single-CPU virtual timer diagnostic

This original C11 module tests one non-secure, level-sensitive GICv3 private interrupt through callbacks. It assumes firmware has already set up the distributor, powered the boot CPU redistributor, granted EL1 system-register access and enabled non-secure Group 1 delivery. It deliberately refuses to reconfigure those global or security-sensitive settings.

**Current scope.** The controller and test model build and run independently of XNU. A platform integrator still has to verify the handoff, supply restricted Device-memory mappings, and arrange exclusive local timer ownership. The code has not run on hardware. It does not install interrupt vectors, wake other CPUs, access EL3, program security groups, touch storage or issue resets.

## Files

- `sweet_irq.h` defines the public API, callback table and fixed hardware ranges.
- `sweet_irq.c` discovers the CPU0 redistributor and implements one-shot arm, service, cancellation and restoration.
- `sweet_irq_el1.c` supplies optional AArch64 register-access functions. Only the target build needs this file. The adapters assume the kernel already verified that the listed EL1 accesses cannot trap. They do not catch synchronous exceptions.
- `test_irq.c` is an isolated register model. Its test definitions are synthetic. Never link it into the kernel.

## Integration contract

1. Use a single, zero-initialized `struct sweet_irq` and a stable `const struct sweet_irq_io`. Keep calls serialized on CPU0 at non-secure EL1 with IRQs masked and no concurrent dispatcher. This is a polling diagnostic for a brief exclusive window.
2. The platform must explicitly confirm that PPI 19 and the virtual timer belong to this diagnostic before setting `exclusive_nonsecure_timer_ppi` to `SWEET_IRQ_TIMER_ID`. Treat an unknown assignment as unavailable. Reads that return zero do not prove ownership. Do not infer permission from addresses or from this test model.
3. Supply checked, bounded, aligned 32-bit Device-memory accesses in `read32` and `write32`. The address parameter is a physical register identifier. Never cast it directly to a pointer. Map the distributor window read-only. Allow reads of the frame ID and type in the eight redistributor frames. Within the matched frame, restrict writes to offsets `0x10100`, `0x10180` and `0x10280` and value `1u << 19` only. These affect only the assigned timer PPI. All other writes must fail. The module does not change routing, priorities, trigger configuration or sleep state.
4. An AArch64 kernel may supply `sweet_irq_el1_read`, `sweet_irq_el1_write` and `sweet_irq_el1_barrier` for the system operations. The optional adapter writes virtual timer control, relative or absolute deadline, and Group 1 completion only. It uses combined priority drop and deactivation. Do not use a split EOI configuration.
5. `sweet_irq_init(&state, &io)` performs read-only discovery and readiness checks. It requires the expected frame topology, affinity zero, a 19.2 MHz counter, an idle virtual timer, an unclaimed PPI, an awake redistributor, and a priority that the current CPU interface permits. No hardware changes occur on discovery failure.
6. `sweet_irq_arm(&state, ticks)` accepts a positive signed 32-bit interval in counter ticks. For example, 19,200 ticks correspond to 1 ms. It repeats readiness checks before enabling PPI 19, verifies readback, and programs the virtual timer. It does not change the global IRQ mask.
7. Call `sweet_irq_service(&state)` only within an independently bounded polling loop. `SWEET_IRQ_AGAIN` means no confirmed tick yet. A different pending interrupt returns `SWEET_IRQ_BUSY` before claiming it. The service uses HPPIR1, IAR1 and EOIR1 directly, so never call it after a dispatcher has already acknowledged an IRQ. If a different interrupt races the peek and the acknowledgement, the service completes the claim once and marks the experiment failed. The surrounding platform must exclude such races.
8. A successful tick restores the saved timer configuration and disables the assigned PPI. `sweet_irq_stop(&state)` cancels an armed timer or closes an idle session. On timeout stop the session. On any other error abort the trial and attempt cleanup if the same owner still has a valid idle or armed session. A failed state means restoration cannot be guaranteed. Do not continue boot or attempt another timer operation in that state.

Each register callback must return promptly with zero on success and a nonzero value on failure. An IAR read must never report failure after already claiming an interrupt. The write-pending poll limit is 256 reads. This software limit cannot recover from a peripheral access or callback that never returns. Interrupt arrival on actual hardware, priority filtering, counter behavior, cancellation ordering and fault recovery remain unverified.

## Host verification

From this directory, with an existing C11 compiler, run

```sh
clang -std=c11 -O2 -Wall -Wextra -Werror -Wmissing-prototypes sweet_irq.c test_irq.c -o test-irq
./test-irq
```

A zero result indicates the assertions passed. The model places CPU0 at a nonzero redistributor index, rejects mismatches and busy hardware, checks bounded write-pending timeouts, and exercises ordinary ticks, spurious and racing claims, preservation of unrelated PPI bits, cancellation and failed writes. It records every unapproved MMIO access as a test failure.

## Public hardware references

- Xiaomi's [SDM Magpie device tree](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/sweet-r-oss/arch/arm64/boot/dts/qcom/sdmmagpie.dtsi#L723-L774) gives the GICD and GICR windows, 19.2 MHz frequency and four timer PPIs. Its [CPU nodes](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/sweet-r-oss/arch/arm64/boot/dts/qcom/sdmmagpie.dtsi#L52-L330) describe the affinity layout.
- Linux's [architected timer binding](https://github.com/torvalds/linux/blob/master/Documentation/devicetree/bindings/timer/arm%2Carch_timer.yaml#L28-L35) places the EL1 virtual timer third. The SoC tree specifies PPI 3, giving INTID 19 when added to the PPI base of 16.
- Arm's [GICv3 and GICv4 software overview](https://documentation-service.arm.com/static/5f1068720daa596235e7f6ef) describes redistributor affinity and the CPU interface. Linux's [GICv3 register definitions](https://github.com/torvalds/linux/blob/v6.6/include/linux/irqchip/arm-gic-v3.h) cover the 128 KiB frame stride, status and enable bits, interrupt registers and EOI mode.
- Linux's [timer control bits](https://github.com/torvalds/linux/blob/v6.6/include/clocksource/arm_arch_timer.h#L14-L16), [AArch64 timer interfaces](https://github.com/torvalds/linux/blob/v6.6/arch/arm64/include/asm/arch_timer.h) and [GICv3 CPU interface](https://github.com/torvalds/linux/blob/v6.6/arch/arm64/include/asm/arch_gicv3.h) document the relevant EL1-visible system registers.
