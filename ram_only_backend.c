/* Local diagnostic backend for the SWEET storage interface. This file never binds
 * a controller, reads GPT or registers a device. All parameters are ignored.
 * No firmware, console, scheduling or allocation calls. No persistent state.
 * These eight entry points implement no device or log backend.
 */
#if defined(KERNEL) || defined(SWEET_LAB_SDK)
#include <stdint.h>
#include <sys/types.h>
#include <sys/errno.h>
#else
/* Exact-width Darwin types for the standalone ABI check without SDK headers. */
typedef __INT32_TYPE__ dev_t;
typedef __UINT8_TYPE__ uint8_t;
typedef __UINT32_TYPE__ uint32_t;
typedef __UINT64_TYPE__ uint64_t;
#define ENXIO 6
#endif

int sweet_ufs_rootdev(dev_t *dev);
int sweet_ufs_flush_final(void);
int sweet_ufs_part_size(const char *name, uint8_t *lun, uint64_t *bytes);
int sweet_ufs_read_part(const char *name, uint64_t off, void *dst, uint64_t len);
void sweet_log_append(const char *text, int size);
uint32_t sweet_log_copy(uint64_t *pos, char *out, uint32_t maximum);
uint64_t sweet_log_position(void);
void sweet_log_sync(void);

_Static_assert(sizeof(dev_t)==4 && sizeof(uint32_t)==4 && sizeof(uint64_t)==8 &&
               sizeof(void*)==8 && ENXIO==6, "Unexpected target ABI");
#define SWEET_LAB_EXPORT __attribute__((used,noinline,visibility("default")))

SWEET_LAB_EXPORT int sweet_ufs_rootdev(dev_t *dev)
{
    (void)dev;
    return ENXIO;
}

SWEET_LAB_EXPORT int sweet_ufs_flush_final(void)
{
    return ENXIO;
}

SWEET_LAB_EXPORT int sweet_ufs_part_size(const char *name, uint8_t *lun, uint64_t *bytes)
{
    (void)name; (void)lun; (void)bytes;
    return ENXIO;
}

SWEET_LAB_EXPORT int sweet_ufs_read_part(const char *name, uint64_t off, void *dst, uint64_t len)
{
    (void)name; (void)off; (void)dst; (void)len;
    return ENXIO;
}

SWEET_LAB_EXPORT void sweet_log_append(const char *text, int size)
{
    (void)text; (void)size;
}

SWEET_LAB_EXPORT uint32_t sweet_log_copy(uint64_t *pos, char *out, uint32_t maximum)
{
    (void)pos; (void)out; (void)maximum;
    return 0;
}

SWEET_LAB_EXPORT uint64_t sweet_log_position(void)
{
    return 0;
}

SWEET_LAB_EXPORT void sweet_log_sync(void)
{
}
