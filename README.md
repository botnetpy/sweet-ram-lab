# SWEET RAM-root lab

The active [iOS 16 experiment](ios16/README.md) targets plain ARM64 and XNU 8796.141.3. Its [manual workflow](.github/workflows/ios16.yml) uses only public sources and preinstalled tools. The diagnostic requires a single read-only RAM disk. There is no phone image or deployment step.

## Earlier XNU 12377 experiment

Experimental SM7150 support for [Apple XNU 12377.121.6](https://github.com/apple-oss-distributions/xnu/tree/ac9718fb1af618d5ce8678d0dc6e8a58f252216f). This repository contains original sources and runner instructions. **No bootable kernel, firmware, signed root volume or phone deployment is supplied.**

### What the two XNU 12377 jobs mean

The [manual kernel workflow](.github/workflows/kernel.yml) uses standard Intel macOS runners in this public repository. The workflow has read-only repository access. There are no artifact uploads or signing credentials.

* **SWEET board components** checks the pinned public header ABI, builds two experimental archives for ARM64 and ARM64e, checks imports, and runs synthetic memory, device and interrupt tests. These archives cover the board modules only. They cannot substitute for a complete platform library.
* **RELEASE ARM64 SWEET** stages a clean ephemeral Apple checkout, runs sanitized host tests and builds the [partial SWEET platform library](board/platform/). It invokes the XNU build with the archive path and propagates dependency and kernel failures. The native SDK supplies the tools. A separate temporary directory holds AvailabilityVersions, installed XNU headers and libfirehose. The [independent checks](.github/workflows/macos.yml) run the RAM-root and platform tests without the KDK or kernel build.

The full build uses Xcode 26.5 on macos-26-intel. Each manual run fetches the 1.18 GB [25F71 KDK image from a third-party mirror](https://github.com/dortania/KdkSupportPkg/releases/tag/25F71). [kdk.sh](board/kdk.sh) requires the pinned SHA-256, Apple's package signature, the [published Apple update CA fingerprint](https://support.apple.com/en-us/102130) and the expected release identity. It expands the package only on the temporary runner. The workflow does not install the KDK, upload its contents or substitute security headers from other releases.

The [verified package scanner](board/inspect_inputs.py) checks two components of the same signed 25F71 installer. Both API headers are in the KDK_SDK component. The CoreEntitlements V2 kernel table header is in the KDK component. The scanner checks the exact package identities, declared destinations and header paths. The runner creates a temporary include tree for these two families only. No Apple headers or object files are published.

The [source interface tests](board/interfaces/) exercise restricted project-owned readers with public AMFI declarations. Their headers are excluded from the kernel. Actual providers, trusted firmware and a hardware security monitor remain necessary.

The board profile omits the optional Apple CPMU telemetry drivers. All security groups retain their upstream values. The overlay also preserves the pointer width in the selector and cache-dispatch paths. A host test exercises the five modified cache callbacks with synthetic values. A hardware callback provider still needs the same 64-bit interface.

## Board work

[stage.py](board/stage.py) checks the exact upstream revision, registers the target, adds board modules to the platform expert and checks the paths changed. It leaves the Apple configuration files and security tree intact. The cache line and granule settings describe required geometry, subject to hardware verification. The target keeps the ARM64e call ABI and requires page-table protection, kernel integrity, and secure BSD root validation.

* [Boot memory](board/boot/sweet_boot.c) validates a packed single-bank layout with 16 KiB pages, a 16 MiB RAM disk, one tree page and one boot-arguments page. [Handoff](board/handoff.c) compares the kernel extent and original boot-argument address, validates the live device-tree translation and checks the memory disk in 4 KiB units. This assumes a trusted loader has verified the actual RAM bank and image. It cannot prove physical ownership.
* [Root selection](board/root.inc) requires an exact md0 request, rejects conflicts and checks the device before mounting. A failed mount stops the attempt. The original post-mount secure-root call remains mandatory. A platform implementation must provide real affirmative validation. The lab does not provide trust anchors or authenticate disk content.
* [Storage restrictions](board/storage.py) restrict BSD block registration and dynamic disk character registration, deny generic memory-device creation and limit the private path to one reservation. On SWEET the polled file operations return unsupported and the original polled disk transfer code is excluded. [Unit tests](board/test_storage.c) exercise registration policy. The kernel job checks the polled object's imports for selected direct I/O paths. The original standalone denial backend is a test fixture outside the kernel build.
* [Interrupt and timer code](board/irq/README.md) implements a single-CPU GICv3 virtual-timer diagnostic. No live dispatch or MMIO mapping is activated. Verified non-secure ownership and a platform interrupt implementation are still required.
* [CPU startup](board/sweet_cpu.py) checks the expected boot CPU affinity. The [protected CPU build](board/protected_cpu.py) compiles a required ARM64e ABI with pointer authentication enabled. The legacy XNU guard selects signed thread, task and page-map state across the target. It provides no evidence of CPU support. Assembly references mandatory external services for boot key provisioning, context changes, user key selection and rejection. No implementation of those services is supplied. The target cannot run on hardware without verified address and generic pointer authentication, 16 KiB translation and protected per-context keys.
* [Monitor transactions](board/monitor/README.md) require an authenticated platform provider before platform initialization completes. The build inspects the generated objects for the expected dependencies. No test implementations are linked to XNU.
* [ARM platform sources](board/platform_sources.py) select the public XNU page-map and ARM64 startup, context, cache and exception units for the PPL profile. This requires vendor CPU initialization and DMA protection. The Apple-specific AMCC sources in the optional assembly group are absent from the public tree. Selecting sources cannot establish hardware enforcement or safe device use.
* The release job uses Make's keep-going option to expose independent errors in a single run. Failed prerequisites still fail the build. Reserved-identifier warnings, assignments used only in some configurations and Clang's constant-folded array extension are reported without promotion to errors. The build retains pointer-width and precision diagnostics. [The diagnostic summary](board/diagnostics.py) is bounded. A successful component build does not establish that every warning was safe.

## Remaining requirements

Apple's [build instructions](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/README.md#L23-L170) and [platform link rule](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/makedefs/MakeInc.def#L1147-L1156) identify additional build inputs. An Apple KDK alone would not implement SWEET. The board requires working platform initialization, interrupts, page-table and executable-memory protection, an authenticated boot chain, a compatible filesystem implementation, and a complete platform support library. An ARM64e archive proves compiler output only. No phone compatibility is established.

A storage isolation audit must cover all linked drivers, raw character devices, panic and power-management paths, NVRAM, direct MMIO and DMA. Device recovery and full-system behavior remain untested. A component pass or even a successful kernel link cannot establish safe deployment.
