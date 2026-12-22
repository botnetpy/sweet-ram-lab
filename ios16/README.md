# Native ARM64 SWEET experiment for XNU 8796

The [reference project](https://github.com/dipa-studio/ios-sweet/tree/45263bee51df4a0f55cdf9c649af886399488ddb) reports a working iPhone X 16.7.16 interface on a Redmi Note 10 Pro. Its full system installation erases Android user data. This project uses a different root on a RAM disk for early diagnostics. It contains no Apple mobile system files. There is no installer.

## What CI measures

The two jobs in [ios16.yml](../.github/workflows/ios16.yml) use a temporary standard macOS runner. They have read access and publish logs only.

* **ARM64 RAM components** compiles the [pinned ARM64 header](https://github.com/apple-oss-distributions/xnu/blob/1b191cb58250d0705d8a51287127505aa4bc0789/pexpert/pexpert/arm64/boot.h) with the board interface and checks the ARM64 object subtype and imports. It runs synthetic host tests with address and undefined-behavior sanitizers. The combined object is relocatable. It has no kernel entry point.
* **RELEASE ARM64 SWEET** adds [storage guards](storage.py) and [the machine configuration](stage.py) to an isolated checkout of Apple's public 8796.141.3 code. It builds AvailabilityVersions 121, headers and the ARM64 Firehose library and requests a full kernel build. Compiler failures and timeouts fail the job. Kernel compilation cannot establish that a board boots.

This workflow stays separate from the 12377 ARM64e experiment. The [reference toolchain](https://github.com/dipa-studio/ios-sweet/blob/45263bee51df4a0f55cdf9c649af886399488ddb/.github/workflows/xnu.yml) used Xcode 15 on a [retired macOS image](https://blog.github.com/changelog/2026-10-01-github-actions-macos-14-runner-image-retirement/). The experiment uses an installed Xcode 16 toolchain for the kernel. The signed code, protected page map, kernel integrity and secure root requirements remain in place. No substitute trust service is included.

## Boot contract

The SWEET profile omits unsupported Apple profiling counters. Xcode's suggestions for C++ override annotations and its stricter legacy function-pointer cast warnings remain visible during the 8796 build. Those call sites require review before device use.

The input and kernel command fields are both 608 bytes. Only `rd=md0` followed by zeros is accepted. The loader places the 16 MiB test volume at the first 16 KiB boundary after the kernel. A page each follows for the Apple Device Tree and the 736-byte boot argument structure. The tree contains the physical disk address while the kernel receives the tree's virtual address. A loader must supply validated memory ownership, mappings, authenticated contents and fresh entropy before any handoff.

The read-only driver gates and root-selection checks limit registration to one memory device. The VFS guard limits the initial attempt to the HFS provider, rejects device substitution and requires a read-only mount. A separate trusted platform response is mandatory. The HFSX test recognizes a narrow synthetic catalog. Mount support and authentication still require real implementations.

## Scope of the screen test

The separate [ARM64 model job](../.github/workflows/arm-models.yml) runs the viewport, root policy, memory, timer, CPU and storage models on an Apple silicon runner. It does not require a kernel checkout.

The [viewport code](panel.c) fits the reference 1125 × 2436 portrait canvas into 1080 × 2400 and rejects touches in the 30 top and 31 bottom margin rows. It assumes a decoded contact and a CPU-owned array of matching 32-bit pixels. The test never touches device memory. Scanout ownership, clocks, the Goodix bus, power, hardware interrupts and delivery to mobile applications remain separate work.

No phone boot, recovery or storage isolation has been demonstrated by these jobs.
