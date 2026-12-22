/* Fatal rejection paths. Entry by direct branch, possibly before the MMU.
 * No stack, LR, key, system register, exception, or data mapping is assumed.
 */
#if !defined(__arm64e__) || !defined(__APPLE__)
#error SWEET requires the ARM64e Mach-O build
#endif

.text
.p2align 2
.globl _sweet_vendor_pac_reject
_sweet_vendor_pac_reject:
1:  b 1b

.p2align 2
.globl _sweet_vendor_cpu_reject
_sweet_vendor_cpu_reject:
2:  b 2b
