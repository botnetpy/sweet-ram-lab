# SWEET monitor policy

This directory separates **trusted-side policy**, **kernel verification** and the **platform implementation**. It supplies the first two pieces. There is no signed secure firmware, EL3 runtime, hardware transport or authenticated device backend in the repository.

## Trusted execution side

[service.c](service.c) accepts only an independently provisioned, immutable, valid map and a trusted hardware interface. It admits reset installation once, protection once and subsequent readback requests in strict sequence. It validates the complete request against the private boot plan before any side effects. It rejects stale or mismatched requests. A failed or uncertain hardware transaction permanently closes that service instance for the boot.

The platform must privately initialize and serialize this state in a trusted environment. It must authenticate the source of requests, copy and validate inputs at its boundary, protect its own code, data, stack and counters, and supply genuine [hardware operations](seal.h). No trust follows from an address, a flag, a nonzero epoch or an apparently successful function call.

The [readback verifier](policy.c) checks ranges and exact agreement on the boot epoch, operation sequence, vector, bank, code, read-only data, reset data, RAM root, page tables and address width. After lockdown the service requires all eight protections in the contract, including DMA isolation, no writable aliases and irreversible enforcement for the boot. A vendor implementation must enforce and independently observe those conditions. The mask is an assertion about hardware, never the mechanism that enforces it.

## XNU side

[The staging script](attach.py) selects the SWEET transaction at boot CPU reset registration, during machine lockdown and before RAM-root registration. Other boards retain their original paths. [The kernel verifier](gate.c) requires three strong imports for an authenticated boot plan, a request and fresh protected readback. Each request follows validation of the plan, phase and applicable physical ranges. A successful transport return alone cannot authorize progress. The provider must keep replay state independent of the normal-world kernel. All three functions require a real transport.

## Testing

[Page protection](pages.h) checks nonempty ranges, rejects wraparound and requires whole 16 KiB pages for code signing. The provider must authenticate both the transition and fresh readback for the exact request. A receipt alone cannot authorize access. The platform must independently verify translation, ownership, permitted transitions, DMA isolation and replay state. Firmware and the actual page ownership service remain unavailable.

The public XNU callers of the two code-signing page helpers depend on Apple monitor configuration. SWEET explicitly retains these helpers for [inspection in compiler bitcode](check_pin.py). The audit requires both the page request and protected readback in each function. Retention does not activate an Apple monitor or establish runtime coverage. No unused-function warning is disabled.

The first accepted reset response pins the entire plan for this boot. Lockdown and root verification must match it, even if a different map has an internally consistent proof. The [late-constant section](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/libkern/libkern/section_keywords.h#L41-L51) holds the pinned copy. The atomic phase counter remains separate. Any error, invalid order, re-entry or replay closes the session. The actual vendor service must independently authenticate each response and enforce freshness. Symbol checks confirm the object section only. Hardware write protection remains unverified.

Each kernel test starts a new host process. This includes fourteen cases in which the plan and proof switch together at lockdown or at root verification. There is no in-process reset API.

[The placement check](check_pin.py) distinguishes native Mach-O from LLVM bitcode. The [release build uses link-time optimization](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/makedefs/MakeInc.def#L1289-L1319). For bitcode the check reads the retained variable and its declared section through Clang. An actual linked kernel would require a separate inspection of the [final segment mapping](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/makedefs/MakeInc.def#L1045-L1061) and runtime protection.

[The runner](check.sh) runs 72 isolated synthetic sessions under sanitizers, including 15 transport fault cases. It checks that all three vendor imports fail to link without a provider, builds three freestanding ARM64 ELF objects and an ARM64e verifier, and inspects the symbols. Synthetic providers are confined to host test files. There is no firmware image, device operation or working reset vector. No component establishes hardware pointer authentication or platform compatibility.
