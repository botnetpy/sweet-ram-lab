/* Isolated candidate for an XNU memory-device registration check. A failed
 * result must terminate the diagnostic before any mount or alternative root.
 * No call to a disk fallback, log, userland, reset, or actual mount is made.
 */
#include "binding.h"
#include "md_api.h"  /* generated from the pinned public XNU declarations */

_Static_assert(sizeof(dev_t)==4, "unexpected Darwin device ID width");

enum lab_result lab_check_registration(const struct lab_input *in, dev_t *verified)
{
    if (!verified) return LAB_REJECTED;
    *verified = (dev_t)-1;
    if (!in || !lab_xnu_cmd(in->command, in->command_size) ||
        !lab_can_register(in->pa,in->length,in->property_size,
                          in->reserved_start,in->reserved_end,-1,in->has_alternate_root) ||
        !in->translated_start || (in->translated_start & (SWEET_LAB_PAGE_BYTES-1)) ||
        in->length > UINT64_MAX-in->translated_start ||
        in->translated_last != in->translated_start + in->length-1)
        return LAB_REJECTED;

    if (mdevlookup(0)!=(dev_t)-1) return LAB_OCCUPIED;
    /* Match the 4 KiB units and virtual-address mode of the XNU memdev API. */
#if defined(ARM64_BOARD_CONFIG_SWEET)
    dev_t created=sweet_md0_add(-1,in->translated_start>>12,(unsigned)(in->length>>12),0);
#else
    dev_t created=mdevadd(-1,in->translated_start>>12,(unsigned)(in->length>>12),0);
#endif
    if (created<0) return LAB_ADD_FAILED;
    dev_t unit=mdevlookup(0);
    if (created!=unit) return LAB_RANGE_FAILED;
    uint64_t start=0, length=0;
    if (mdevgetrange(0,&start,&length)!=0 ||
        start!=in->translated_start || length!=in->length)
        return LAB_RANGE_FAILED;
    *verified=unit;
    return LAB_OK;
}
