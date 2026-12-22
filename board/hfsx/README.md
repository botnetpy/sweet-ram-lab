# SweetTest RAM-root preflight

[The parser](sweet_hfsx.c) reads an immutable, previously mapped 16 MiB byte span. It only recognizes the lab’s fresh HFSX v5 format. It has no mount, media, allocation or execution interface. It uses byte reads for unaligned fields and bounds offsets before dereferencing. Its full scan of the image includes allocation slack and free space.

The profile fixes a clean, unjournaled header and matching alternate, a 4 KiB allocation bitmap, an empty extent-overflow tree, a single binary-order catalog leaf, and one contiguous file. The expected objects are the volume root, `dev`, `sbin` and `sbin/launchd`. Every catalog item has a matching thread and fixed mode, parent and ID. All forks are bounded independently of their on-disk offsets. See [Apple TN1150](https://developer.apple.com/library/archive/technotes/tn/tn1150.html) for the disk structures.

[The API](sweet_hfsx.h) distinguishes three outcomes. The caller must compare the enum explicitly.

* `SWEET_HFSX_INVALID` rejects malformed or unsupported input.
* `SWEET_HFSX_DIAGNOSTIC` identifies a local ad hoc ARM64 diagnostic layout. It cannot authorize a protected launch.
* `SWEET_HFSX_CANDIDATE` recognizes a narrow Mach-O layout with a separate signature wrapper. It proves neither valid code nor a valid signature. Trusted boot, XNU code signing, secure-root validation, an actual filesystem provider and independently verified isolation are all still required.

[The test generator](test_fixture.py) supplies entirely synthetic metadata through a pipe. The four bytes `TEST` stand in for the process body and the sample signature payload. These have no execution or trust meaning. [Tests](test_hfsx.c) include mismatched and coherently altered headers, offset tables, parent and thread corruption, hidden blocks, segment bounds and ad hoc classification. A changed payload can retain its structural classification, demonstrating why authentication remains necessary. The runner does not mount or execute the samples.
