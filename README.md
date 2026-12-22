# SWEET RAM-root lab

This manual GitHub Actions workflow checks the ARM64 boot interface and a storage-denying component for a RAM-only research kernel. It uses a standard macOS runner, Xcode 26.1.1 and [Apple XNU 12377.121.6](https://github.com/apple-oss-distributions/xnu/tree/ac9718fb1af618d5ce8678d0dc6e8a58f252216f).

**A passing run covers components only.** Apple's [machine table](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/makedefs/MakeInc.def#L24-L34) lacks the SWEET board. A complete kernel needs compatible board support, independently verified RAM reservations and recovery, and a review of all paths that can reach persistent storage. No firmware or boot image is published.

The workflow validates the pinned source, compiles the actual ARM64 boot header, tests the 608-byte loader and 1,024-byte kernel fields separately, checks device identity and RAM ranges, and links the test objects into a relocatable ARM64 object. The host tests use synthetic addresses and no device interface. The command-line gate accepts one zero-padded RAM root selector. A kernel integration must stop before device discovery on a bad selection and must never retry a failed mount on another disk.

A manual dispatch from the public repository's default branch is the only trigger. The job has read-only repository access and uses no caches or artifact uploads. The summary records the limitations and component hashes.

The memory-device registration candidate compiles against declarations extracted from the verified public XNU source. Its ARM64 object may import only the three XNU memory-device APIs. Native tests supply mock implementations. A missing or conflicting reservation, a preexisting unit zero, an inconsistent device ID, an invalid translation or a mismatched returned range stops the model. The tests assume serialized calls and a separately verified memory map. No XNU source is patched or executed.
