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
_Static_assert(sizeof(boot_args) == SWEET_LAB_BOOT_BYTES, "boot argument struct");
_Static_assert(offsetof(boot_args,Video) == 40, "video offset");
_Static_assert(offsetof(boot_args,deviceTreeP) == 96, "device tree offset");
_Static_assert(offsetof(boot_args,CommandLine) == 108, "command offset");
_Static_assert(offsetof(boot_args,bootFlags) == SWEET_LAB_FLAGS_OFFSET, "flags offset");
_Static_assert(offsetof(boot_args,memSizeActual) == SWEET_LAB_FLAGS_OFFSET + 8, "RAM size offset");

int lab_command_allowed(const boot_args *args);
int lab_command_allowed(const boot_args *args)
{
    return args && lab_xnu_cmd(args->CommandLine,sizeof(args->CommandLine));
}
