# SWEET trust-cache structure reader

This freestanding C11 reader checks the shape of a single immutable span of raw bytes. It allocates no memory and performs no I/O. Callers must keep the complete input readable and unchanged during each call.

* `sweet_tc_validate` reports structural acceptance as `SWEET_TC_STRUCTURAL_ONLY` or gives a rejection reason.
* `sweet_tc_contains` validates the entire span on every call, including entries after a possible match. It then checks whether a nonzero 20-byte identifier occurs. Compare its result explicitly with `SWEET_TC_PRESENT`. Malformed input gives `SWEET_TC_MALFORMED`, which is nonzero. Membership in arbitrary input carries no authority.

## Accepted subset

[XNU 12377.121.6](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/kern/trustcache.h#L38-L69) documents sorted version 1 identifiers and limits version 0 to BridgeOS. [Apple's older public format declarations](https://github.com/apple-oss-distributions/xnu/blob/xnu-8796.101.5/EXTERNAL_HEADERS/TrustCache/RawTypes.h) also document version 2. The reader accepts a narrow little-endian subset of those two packed formats. It rejects version 0 and other unsupported versions.

The 24-byte header holds a 32-bit version, 16 opaque UUID bytes, and a 32-bit count. Version 1 entries occupy 22 bytes. Version 2 entries occupy 24 bytes. Each contains a 20-byte opaque identifier, a [public code-directory type tag](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/kern/cs_blobs.h#L133-L143) from 1 through 4, and a flags byte. The accepted flag masks are 0x01 and 0x03 respectively. The reader requires both extra version 2 bytes to be zero because it does not interpret constraint categories.

Lab restrictions require a nonzero UUID, 1 to 65,536 nonzero identifiers in strictly increasing unsigned byte order, and an exact byte extent. Truncation, duplicate identifiers even with different metadata, extra bytes and unsupported bits cause rejection. The count limit bounds validation work and is specific to this reader.

## Trust boundary

Neither result establishes authenticity, eligibility or signing validity. No provider, signature validation, mutable trust state or activation path is implemented. This module cannot replace the [version 4 AMFI trust-cache interface](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/libkern/libkern/amfi/amfi.h#L138-L145). The release workflow resolves the genuine `TrustCache/API.h` from the signed KDK SDK component. Apple describes the role of authenticated input in its [platform security guide](https://support.apple.com/guide/security/trust-caches-sec7d38fbf97/web).

`test_tc.c` uses synthetic bytes only. It covers unaligned input, every truncation of both three-entry test spans, byte ordering at all 20 positions, strict metadata validation, exact length, overflowing counts, missing identifiers, duplicates and invalid trailing entries. The tests establish parser behavior only.
