/* Synthetic file-system dispatch checks only. */
#include <stdio.h>
#include "root_policy.h"

int main(void)
{
    const char *names[]={"hfs", "HFS", "hfsx", "apfs", "nfs", "", "hf", NULL};
    unsigned cases=0;
    for (unsigned i=0; i<sizeof(names)/sizeof(names[0]); i++) {
        for (unsigned n=0; n<8; n++) {
            if (sweet16_hfs_provider(names[i],n) != (i==0 && n>=4)) return 1;
            cases++;
        }
    }
    unsigned vnodes[2]={0,0};
    const void *ptr[]={NULL, vnodes, vnodes+1};
    for (unsigned i=0; i<3; i++)
    for (unsigned j=0; j<3; j++)
    for (unsigned k=0; k<3; k++)
    for (unsigned mask=0; mask<8; mask++) {
        int good=mask==7 && i && i==j && j==k;
        if (sweet16_mount_bound(ptr[i],ptr[j],ptr[k],mask&1,mask&2,mask&4)!=good) return 1;
        cases++;
    }
    printf("SWEET16 %u root filesystem dispatch checks passed\n",cases);
    return 0;
}
