/* Coordinate conversion for the reference portrait screen. No MMIO or HID. */
#ifndef SWEET16_PANEL_H
#define SWEET16_PANEL_H
#include <stddef.h>
#include <stdint.h>

enum {
    SWEET16_SOURCE_WIDTH=1125, SWEET16_SOURCE_HEIGHT=2436,
    SWEET16_WIDTH=1080, SWEET16_HEIGHT=2400,
    SWEET16_ACTIVE=(SWEET16_SOURCE_HEIGHT*SWEET16_WIDTH+SWEET16_SOURCE_WIDTH/2)/SWEET16_SOURCE_WIDTH,
    SWEET16_TOP=(SWEET16_HEIGHT-SWEET16_ACTIVE)/2
};

struct sweet16_point { unsigned x, y; };

/* Caller has already decoded a single contact and normalized orientation.
 * Reject contacts in the letterbox. Treat rejection as a lift if tracking. */
int sweet16_contact(unsigned x, unsigned y, struct sweet16_point *out);

/* Both buffers must be ordinary private CPU memory, aligned and distinct.
 * The format of each packed word is unchanged. Strides and capacities
 * count 32-bit pixels. No writes on error. No hardware access is implied. */
int sweet16_frame(const uint32_t *source, size_t src_words, size_t src_pitch,
                  uint32_t *target, size_t dst_words, size_t dst_pitch);
#endif
