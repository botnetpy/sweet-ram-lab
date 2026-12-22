/* Compile against the actual public XNU ARM64 boot header.
 * These assertions check the kernel side of the interface only. */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <mach/vm_types.h>
#include <pexpert/arm64/boot.h>
#include "ram_guard.h"

_Static_assert(sizeof(void *) == 8, "requires LP64");
_Static_assert(BOOT_LINE_LENGTH == SWEET_LAB_XNU_BYTES, "kernel command length");
_Static_assert(sizeof(boot_args) == 1152, "boot argument struct");
_Static_assert(offsetof(boot_args,CommandLine) == 108, "command offset");
_Static_assert(offsetof(boot_args,bootFlags) == 1136, "flags offset");
_Static_assert(offsetof(boot_args,memSizeActual) == 1144, "RAM size offset");

int lab_command_allowed(const boot_args *args);
int lab_command_allowed(const boot_args *args)
{
    return args && lab_xnu_cmd(args->CommandLine,sizeof(args->CommandLine));
}
