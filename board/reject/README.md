# Fatal rejection paths

[The two entry points](reject.S) permanently stop forward progress on the rejecting CPU. The [key bootstrap and switch](../protected_cpu.py) branch to `sweet_vendor_pac_reject` after a nonzero status. The [CPU initialization path](../platform_sources.py) branches to `sweet_vendor_cpu_reject` on failure. All three provider calls remain mandatory. These terminal branches supply no CPU configuration, key initialization, monitor operations or authorization.

Each handler is a single direct branch back to its own instruction. Neither handler uses a stack, touches data, changes interrupt masks, invokes firmware or returns. Rejection means an **infinite spin**. It may consume power and leave the display unresponsive. Interrupts, other CPUs and independent watchdog behavior remain outside these two instructions. There is no notification, coordinated machine halt or recovery guarantee.

[The runner check](check.sh) validates the branch and caller structure without executing the ARM code. It verifies the ARM64e Mach-O section, absence of relocations, two strong symbols at distinct offsets and the exact [A64 B encoding](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/include/asm/insn.h#L406) with a zero displacement. A future final link would still require separate inspection of reachability, address placement and the early execution environment.
