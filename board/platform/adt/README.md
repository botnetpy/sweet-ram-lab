# SM7150 device-tree geometry

`sweet_adt_check(const void *tree, size_t n)` accepts one bounded Apple-format device tree. The caller must provide an immutable, readable buffer of the declared length. A result of 1 means the geometry fits this lab profile. A result of 0 means stop. The function allocates no memory, makes no firmware calls and never dereferences any address from the tree.

## Accepted profile

* The root, chosen node, memory map, defaults, eight CPU entries under the CPU container, arm-io and GIC account for exactly 15 nodes. The parser reads the fixed property and node sequence once with no recursion. It requires the expected handles, exact field lengths, NUL-padded names, zero value padding, no additional devices and no trailing bytes. The limit is a single 16 KiB tree page.
* The model is an opaque printable identifier. The RAM bank, RAM disk and room for the final two pages must fit without wraparound. The 16 MiB disk and alignment rules belong to the lab loader. Physical ownership, authenticated contents and the actual kernel boundary require separate verification.
* The eight CPU identities use affinity values 0 through 7 in MPIDR Aff1. Only CPU0 may be running. The six-plus-two clock profile, single logical cluster, cache identifiers and per-core state describe the candidate tree. They do not establish the hardware's live topology or operating frequencies. The bus and memory clocks must be nonzero and consistent across CPU nodes.
* The translated distributor and redistributor windows must match the board description. The timebase is 19.2 MHz and the virtual timer interrupt is INTID 19. The empty controller marker belongs to this diagnostic. No timer MMIO address or active interrupt dispatcher is inferred.

The [XNU tree format](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/pexpert/pexpert/device_tree.h#L55-L88) describes the property and child counts. Xiaomi publishes the [CPU nodes](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/sweet-r-oss/arch/arm64/boot/dts/qcom/sdmmagpie.dtsi#L52-L330), [GIC ranges and timer data](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/sweet-r-oss/arch/arm64/boot/dts/qcom/sdmmagpie.dtsi#L764-L829). The [timer binding](https://github.com/torvalds/linux/blob/master/Documentation/devicetree/bindings/timer/arm%2Carch_timer.yaml#L28-L35) identifies the EL1 virtual interrupt as the third timer entry. The [XNU platform expert](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/pexpert/arm/pe_identify_machine.c#L190-L272) expects additional mapping and timer integration before it can initialize the platform.

## Test coverage

`test_adt.c` constructs a synthetic tree in a deliberately unaligned buffer. It checks every proper prefix, malformed key tails, padding, length flags, node and property duplicates, incorrect CPU state and identity, altered clock data, corrupt GIC windows, a different timer ID and an additional device. Only the test executable should contain that fixture. These checks confer no signature validity, root trust, monitor support or authority to boot.
