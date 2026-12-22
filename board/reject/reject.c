/* Fatal rejection paths. Entry by direct branch, possibly before the MMU.
 * No stack, LR, key, system register, exception, or data mapping is assumed.
 */
#if !defined(__arm64e__) || !defined(__APPLE__) || !__has_feature(ptrauth_calls)
#error SWEET requires the ARM64e Mach-O build
#endif

/* File-scope assembly uses the same kernel pointer ABI as all other
 * archive members while generating no C prologue or epilogue. */
__asm__(".text\n"
        ".p2align 2\n"
        ".globl _sweet_vendor_pac_reject\n"
        "_sweet_vendor_pac_reject:\n"
        "1: b 1b\n"
        ".p2align 2\n"
        ".globl _sweet_vendor_cpu_reject\n"
        "_sweet_vendor_cpu_reject:\n"
        "2: b 2b\n");
