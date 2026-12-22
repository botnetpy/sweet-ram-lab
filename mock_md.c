/* Synthetic host driver for the test executable only. No real devices. */
#include "binding.h"
#include "md_api.h"
#include <stdio.h>

enum scenario { GOOD, OCCUPIED, WRONG_SLOT, ADD_FAILURE, RANGE_ERROR, WRONG_BASE, WRONG_LENGTH };
static enum scenario mode;
static unsigned lookups, adds, ranges, bad_call;
static const uint64_t base=UINT64_C(0x140000000);

dev_t mdevlookup(int unit)
{
    if (unit!=0) ++bad_call;
    ++lookups;
    if (mode==OCCUPIED) return 18;
    return adds && mode!=WRONG_SLOT ? 21 : -1;
}

dev_t mdevadd(int unit, uint64_t start, unsigned int size, int physical)
{
    if (unit!=-1 || start!=(base>>12) || size!=4096 || physical || adds) ++bad_call;
    ++adds;
    return mode==ADD_FAILURE ? -1 : 21;
}

int mdevgetrange(int unit, uint64_t *start, uint64_t *size)
{
    if (unit!=0 || !start || !size || ranges || adds!=1) ++bad_call;
    ++ranges;
    *start=base+(mode==WRONG_BASE ? 4096 : 0);
    *size=SWEET_LAB_DISK_BYTES-(mode==WRONG_LENGTH ? 4096 : 0);
    return mode==RANGE_ERROR ? -1 : 0;
}

static int exercise(const struct lab_input *in, enum scenario scenario,
                    enum lab_result expected, unsigned l, unsigned a, unsigned r)
{
    mode=scenario;
    lookups=adds=ranges=bad_call=0;
    dev_t id=987;
    enum lab_result status=lab_check_registration(in,&id);
    return status==expected && id==(expected==LAB_OK ? 21 : -1) &&
           lookups==l && adds==a && ranges==r && !bad_call;
}
#define CASE(params) do { ++n; if(!exercise params) { fprintf(stderr,"case failed at %d\n",__LINE__); return 1; } } while(0)

int main(void)
{
    unsigned n=0;
    char cmd[1024]="rd=md0";
    const struct lab_input good={
        cmd,sizeof(cmd),16,0x40000000,SWEET_LAB_DISK_BYTES,
        0x40000000,0x41000000,base,base+SWEET_LAB_DISK_BYTES-1,0
    };
    CASE((&good,GOOD,LAB_OK,2,1,1));
    CASE((&good,OCCUPIED,LAB_OCCUPIED,1,0,0));
    CASE((&good,WRONG_SLOT,LAB_RANGE_FAILED,2,1,0));
    CASE((&good,ADD_FAILURE,LAB_ADD_FAILED,1,1,0));
    CASE((&good,RANGE_ERROR,LAB_RANGE_FAILED,2,1,1));
    CASE((&good,WRONG_BASE,LAB_RANGE_FAILED,2,1,1));
    CASE((&good,WRONG_LENGTH,LAB_RANGE_FAILED,2,1,1));
    CASE((NULL,GOOD,LAB_REJECTED,0,0,0));
#define REJECT(field,val) do { struct lab_input x=good; x.field=(val); CASE((&x,GOOD,LAB_REJECTED,0,0,0)); } while(0)
    REJECT(command_size,608);
    REJECT(has_alternate_root,1);
    REJECT(property_size,8);
    REJECT(reserved_end,0x42000000);
    REJECT(pa,0x40004000);
    REJECT(translated_last,base);
    REJECT(translated_start,UINT64_MAX-16383);
    cmd[1023]='X';
    CASE((&good,GOOD,LAB_REJECTED,0,0,0));
    printf("Synthetic memory-device scenarios passed: %u\n",n);
    return 0;
}
