# SWEET entitlement syntax checks

This freestanding C11 parser inspects one already bounded, immutable DER entitlements blob. Its input is the complete slot 7 `CS_GenericBlob`, including the eight-byte header. The caller must verify the outer signature container, identify exactly one such slot, and keep the bytes stable for the entire call.

## Supported profile

* The big-endian magic must equal `0xfade7172`. The big-endian length must equal the submitted byte count, up to 65,535 bytes.
* The DER envelope contains application tag 16, integer version 1, and a context-specific constructed dictionary tagged 16. Only shortest definite lengths are accepted. Every container must end exactly at its declared boundary.
* The dictionary contains at most 64 key/value sequences. Keys must be strictly increasing by unsigned byte order. Each key has 1 to 127 ASCII letters, digits, hyphens, underscores or periods. Periods cannot start or end the key or occur consecutively.
* Values may be canonical booleans, minimally encoded signed 64-bit integers, printable ASCII strings of 1 to 1,024 bytes or sequences of 1 to 32 such strings. Nested dictionaries, arbitrary data, XML, other envelope versions and all other encodings are rejected. These deliberately narrow limits can reject valid Apple entitlements.

## Results

`sweet_entitlements_check` accepts the supported syntax. `sweet_entitlements_check_empty` further requires the dictionary to contain zero keys. The only success result for these two functions is `SWEET_CE_STRUCTURE_ONLY`.

`sweet_entitlements_read_boolean` takes an exact key byte span without a terminating NUL. It reports `SWEET_CE_BOOL_ABSENT`, `SWEET_CE_BOOL_FALSE` or `SWEET_CE_BOOL_TRUE` after validating the entire supported document. An invalid key, malformed tail, duplicate key, unsupported encoding or value of the wrong type for the requested key returns `SWEET_CE_REJECTED`. Compare enum constants explicitly. A nonzero integer can mean rejection.

**No result grants a permission.** A caller still needs a trusted signature, verified binding to the image, entitlement policy and an authenticated platform. Even an empty blob can be supplied by an untrusted party. The parser does not implement or register Apple's private V2 ABI. It never changes AMFI or supplies compatibility declarations for missing Apple headers.

## Evidence and scope

The pinned XNU [blob magic and slot](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/kern/cs_blobs.h#L90-L116), [generic header](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/osfmk/kern/cs_blobs.h#L285-L291) and [slot selection](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/bsd/kern/ubc_subr.c#L607-L616) define the outer wire contract. Apple's [serialized element types](https://github.com/apple-oss-distributions/xnu/blob/ac9718fb1af618d5ce8678d0dc6e8a58f252216f/EXTERNAL_HEADERS/CoreEntitlements/Serialization.h#L20-L48) and [entitlement query documentation](https://developer.apple.com/documentation/lightweightcoderequirements/entitlementsquery) describe the data model. The inner tag choices and key ordering follow [published interoperability examples](https://docs.rs/apple-codesign-quick/latest/src/apple_codesign_quick/signature.rs.html#555-670). They are not a complete specification from Apple.

`test_entitlements.c` uses synthetic fixtures. It tests every one-bit mutation of the empty form, truncations of a mixed dictionary, trailing data, duplicate keys, lookup failures after a match, lengths around DER boundaries, resource limits and invalid primitive encodings. It must remain outside the kernel. Passing these cases does not demonstrate interoperability with a production signing service.
