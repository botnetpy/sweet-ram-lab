# SWEET monitor policy

This directory separates **trusted-side policy**, **kernel verification** and the **platform implementation**. It supplies the first two pieces. There is no signed secure firmware, EL3 runtime, hardware transport or authenticated device backend in the repository.

## Trusted execution side

[service.c](service.c) accepts only an independently provisioned, immutable, valid map and a trusted hardware interface. It admits reset installation once, protection once and subsequent readback requests in strict sequence. It validates the complete request against the private boot plan before any side effects. It rejects stale or mismatched requests. A failed or uncertain hardware transaction permanently closes that service instance for the boot.

The platform must privately initialize and serialize this state in a trusted environment. It must authenticate the source of requests, copy and validate inputs at its boundary, protect its own code, data, stack and counters, and supply genuine [hardware operations](seal.h). No trust follows from an address, a flag, a nonzero epoch or an apparently successful function call.

The [readback verifier](policy.c) checks ranges and exact agreement on the boot epoch, operation sequence, vector, bank, code, read-only data, reset data, RAM root, page tables and address width. After lockdown the service requires all eight protections in the contract, including DMA isolation, no writable aliases and irreversible enforcement for the boot. A vendor implementation must enforce and independently observe those conditions. The mask is an assertion about hardware, never the mechanism that enforces it.

## XNU side

[The staging script](attach.py) adds checks after reset-vector registration, during machine lockdown and before RAM-root registration. It preserves the upstream monitor error and protection calls. [The kernel verifier](gate.c) has two strong imports. They require an authenticated boot plan and a protected, fresh readback tied to that plan. The provider must keep replay state independent of the normal-world kernel. Both functions are absent in the release until a real transport is available.

## Testing

[The runner](check.sh) runs sanitizer tests on synthetic evidence, deliberately checks that a link without both vendor symbols fails, builds three freestanding ARM64 ELF objects and an ARM64e verifier, and inspects the symbols. Synthetic providers are confined to host test files. There is no firmware image, device operation or working reset vector. No component establishes Apple pointer authentication or platform compatibility.
