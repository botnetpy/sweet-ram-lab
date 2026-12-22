# SWEET platform library

[The runner build](../platform.sh) runs four synthetic test suites with Clang AddressSanitizer and UndefinedBehaviorSanitizer. It cross-compiles seven production translation units into an ARM64e static archive and checks the exported names against [exports.txt](exports.txt). The archive stays on the temporary macOS runner. The SWEET-only link rule selects this archive if the XNU build reaches the link step.

The board code includes [boot memory checks](../boot/), [GIC and timer helpers](../irq/), and a [tree reader](adt/). Early initialization compares the tree's physical memory with the boot arguments. Consistency is only useful if the input has an independent trust chain.

## Security boundaries

* The [trust cache reader](trust/) checks a limited record format and membership. Only an authenticated loader and policy engine can decide which cache to use or grant execution.
* The [entitlement reader](entitlements/) validates a restricted DER dictionary and queries booleans. A signed code directory and an authorized policy provider must bind that data to a particular executable.
* The [monitor client](sweet_monitor.c) checks physical ranges, the reset-vector address, operation order, the boot epoch and sequential readback. A missing service returns unavailable. An ambiguous transaction poisons the client state. Only an independent trusted service can protect the reset entry, page tables and executable memory. The test callback is confined to [test_monitor.c](test_monitor.c). The client issues no firmware calls.

These interfaces deliberately use project-specific names. They supply no Apple private ABI, key material, AMFI or Image4 provider, or EL3 firmware. The [XNU trust cache loader](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/bsd/kern/kern_trustcache.c#L405-L424) and [reset registration requirement](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/arm64/cpu.c#L1226-L1230) remain in force. Tests exercise these project interfaces independently. Success cannot establish security or hardware compatibility for a boot attempt.
