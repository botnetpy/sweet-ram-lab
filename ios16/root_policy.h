/* Only for the single SWEET boot thread. This policy never authenticates data. */
#ifndef SWEET16_ROOT_POLICY_H
#define SWEET16_ROOT_POLICY_H

static inline int sweet16_hfs_provider(const char *name, unsigned capacity)
{
    return name && capacity >= 4 && name[0]=='h' && name[1]=='f' &&
           name[2]=='s' && name[3]==0;
}

static inline int sweet16_mount_bound(const void *expected, const void *live,
    const void *device, unsigned ro, unsigned root, unsigned matches)
{
    return expected && expected == live && expected == device && ro && root && matches;
}

#endif
