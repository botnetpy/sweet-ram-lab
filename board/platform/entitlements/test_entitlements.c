/* Synthetic data only. This file must never be part of a kernel build. */
#include "sweet_entitlements.h"

#define CHECK(ok) do { if (!(ok)) return 1; } while (0)
#define STRUCT SWEET_CE_STRUCTURE_ONLY
#define NO SWEET_CE_REJECTED
#define READ(p,n,k) sweet_entitlements_read_boolean(p, n, (const uint8_t *)(k), sizeof(k)-1)

static const uint8_t empty[] = {
    0xfa,0xde,0x71,0x72, 0,0,0,15, 0x70,5, 2,1,1, 0xb0,0
};

static const uint8_t mixed[] = {
    0xfa,0xde,0x71,0x72, 0,0,0,58, 0x70,48, 2,1,1, 0xb0,43,
    0x30,6, 0x0c,1,'a', 1,1,0xff,
    0x30,6, 0x0c,1,'b', 1,1,0,
    0x30,6, 0x0c,1,'c', 2,1,1,
    0x30,7, 0x0c,1,'d', 0x0c,2,'o','k',
    0x30,8, 0x0c,1,'e', 0x30,3,0x0c,1,'v'
};

static void copy(uint8_t *to, const uint8_t *from, size_t n)
{
    for (size_t i = 0; i < n; ++i) to[i] = from[i];
}

static int bad(const uint8_t *p, size_t n)
{
    return sweet_entitlements_check(p,n) == NO &&
           sweet_entitlements_check_empty(p,n) == NO && READ(p,n,"a") == NO;
}

/* These fixture writers are only called with fixed, bounded cases below.
 * Build a single-key blob around independent primitive test encodings. */
static size_t width(size_t n)
{
    return n < 128 ? 2 : (n < 256 ? 3 : 4);
}

static size_t header(uint8_t *p, uint8_t tag, size_t n)
{
    p[0] = tag;
    if (n < 128) {
        p[1] = (uint8_t)n;
    } else if (n < 256) {
        p[1] = 0x81;
        p[2] = (uint8_t)n;
    } else {
        p[1] = 0x82;
        p[2] = (uint8_t)(n >> 8);
        p[3] = (uint8_t)n;
    }
    return width(n);
}

static size_t dict(uint8_t *p, size_t payload)
{
    size_t app = 3 + width(payload) + payload;
    size_t count = 8 + width(app) + app;
    copy(p,empty,8);
    p[6] = (uint8_t)(count >> 8);
    p[7] = (uint8_t)count;
    size_t i = 8 + header(p + 8, 0x70, app);
    copy(p + i,empty + 10,3);
    i += 3;
    return i + header(p + i,0xb0,payload);
}

static size_t single(uint8_t *p, size_t key_n, const uint8_t *encoded, size_t n)
{
    size_t tuple = width(key_n) + key_n + n;
    size_t i = dict(p,width(tuple) + tuple);
    i += header(p + i,0x30,tuple);
    i += header(p + i,0x0c,key_n);
    for (size_t j = 0; j < key_n; ++j) p[i++] = 'a';
    copy(p + i,encoded,n);
    return i + n;
}

static int primitive_tests(void)
{
    uint8_t b[128];
#define TEST_VALUE(expected, ...) do { \
    const uint8_t enc[] = {__VA_ARGS__}; \
    size_t n = single(b,1,enc,sizeof(enc)); \
    CHECK(sweet_entitlements_check(b,n) == (expected)); \
    CHECK(sweet_entitlements_check_empty(b,n) == NO); \
    CHECK(READ(b,n,"a") == NO); \
} while (0)
    TEST_VALUE(STRUCT, 2,1,0);
    TEST_VALUE(STRUCT, 2,1,0x80);
    TEST_VALUE(STRUCT, 2,2,0,0x80);
    TEST_VALUE(STRUCT, 2,2,0xff,0x7f);
    TEST_VALUE(STRUCT, 2,8,0x7f,255,255,255,255,255,255,255);
    TEST_VALUE(STRUCT, 2,8,0x80,0,0,0,0,0,0,0);
    TEST_VALUE(NO, 2,0);
    TEST_VALUE(NO, 2,2,0,127);
    TEST_VALUE(NO, 2,2,255,128);
    TEST_VALUE(NO, 2,9,0,0xff,0,0,0,0,0,0,0);
    TEST_VALUE(NO, 1,0);
    TEST_VALUE(NO, 1,1,1);
    TEST_VALUE(NO, 1,2,0,0);
    TEST_VALUE(NO, 1,1,0,1,1,0);
    TEST_VALUE(NO, 1,0x80,0,0);
    TEST_VALUE(NO, 1,0x81,1,0xff);
    TEST_VALUE(NO, 1,0x82,0,1,0xff);
    TEST_VALUE(NO, 1,0x82,0xff,0xff);
    TEST_VALUE(NO, 1,0x81);
    TEST_VALUE(NO, 1,0x82,0xff);
    TEST_VALUE(NO, 1,0xff);
    TEST_VALUE(NO, 0x1f,0);
    TEST_VALUE(NO, 0x21,1,0);
    TEST_VALUE(NO, 4,1,42);
    TEST_VALUE(NO, 0x0c,0);
    TEST_VALUE(NO, 0x0c,1,0);
    TEST_VALUE(NO, 0x0c,1,127);
    TEST_VALUE(NO, 0x0c,1,0xff);
    TEST_VALUE(NO, 0xb0,0);
    TEST_VALUE(NO, 0x30,0);
    TEST_VALUE(NO, 0x30,6,0x0c,1,'a',1,1,0xff);
    TEST_VALUE(NO, 0x30,2,0x30,0);
    TEST_VALUE(STRUCT, 0x30,6,0x0c,1,'a',0x0c,1,'b');
    return 0;
}

static int limit_tests(void)
{
    uint8_t b[1200], v[1030];
    const size_t lengths[] = {1,120,121,122,126,127,128,129,255,256,257,1024,1025};
    for (size_t i = 0; i < sizeof(lengths)/sizeof(lengths[0]); ++i) {
        size_t length = lengths[i], h = header(v,0x0c,length);
        for (size_t j = 0; j < length; ++j) v[h + j] = 'z';
        size_t n = single(b,1,v,h + length);
        CHECK(sweet_entitlements_check(b,n) == (length <= 1024 ? STRUCT : NO));
        CHECK(READ(b,n,"a") == NO);
    }
    for (size_t items = 32; items <= 33; ++items) {
        size_t i = header(v,0x30,3*items);
        for (size_t j = 0; j < items; ++j) {
            v[i++] = 0x0c; v[i++] = 1; v[i++] = 'x';
        }
        size_t n = single(b,1,v,i);
        CHECK(sweet_entitlements_check(b,n) == (items == 32 ? STRUCT : NO));
    }
    for (size_t keys = 64; keys <= 65; ++keys) {
        size_t i = dict(b,9*keys);
        for (size_t j = 0; j < keys; ++j) {
            b[i++] = 0x30; b[i++] = 7; b[i++] = 0x0c; b[i++] = 2;
            b[i++] = (uint8_t)('0' + j/10);
            b[i++] = (uint8_t)('0' + j%10);
            b[i++] = 1; b[i++] = 1; b[i++] = 0xff;
        }
        CHECK(READ(b,i,"00") == (keys == 64 ? SWEET_CE_BOOL_TRUE : NO));
    }
    const uint8_t flag[] = {1,1,0xff};
    size_t n = single(b,127,flag,3);
    CHECK(READ(b,n,"a") == SWEET_CE_BOOL_ABSENT);
    n = single(b,128,flag,3);
    CHECK(bad(b,n));
    n = single(b,0,flag,3);
    CHECK(bad(b,n));
    n = single(b,4,flag,3);
    b[20] = '.';
    CHECK(READ(b,n,"a.aa") == SWEET_CE_BOOL_TRUE);
    b[21] = '.';
    CHECK(bad(b,n));
    return 0;
}

int main(void)
{
    uint8_t buf[sizeof(mixed) + 2];
    uint8_t *p = buf + 1; /* deliberately unaligned wire bytes */
    CHECK(bad(NULL,15));
    CHECK(bad(empty,SIZE_MAX));
    CHECK(sweet_entitlements_check(empty,sizeof(empty)) == STRUCT);
    CHECK(sweet_entitlements_check_empty(empty,sizeof(empty)) == STRUCT);
    CHECK(READ(empty,sizeof(empty),"a") == SWEET_CE_BOOL_ABSENT);
    for (size_t i = 0; i < sizeof(empty); ++i) {
        for (unsigned j = 0; j < 8; ++j) {
            copy(p,empty,sizeof(empty));
            p[i] ^= (uint8_t)(1u << j);
            CHECK(bad(p,sizeof(empty)));
        }
    }
    const size_t n = sizeof(mixed);
    copy(p,mixed,n);
    CHECK(sweet_entitlements_check(p,n) == STRUCT);
    CHECK(sweet_entitlements_check_empty(p,n) == NO);
    CHECK(READ(p,n,"a") == SWEET_CE_BOOL_TRUE);
    CHECK(READ(p,n,"b") == SWEET_CE_BOOL_FALSE);
    CHECK(READ(p,n,"c") == NO);
    CHECK(READ(p,n,"d") == NO);
    CHECK(READ(p,n,"e") == NO);
    CHECK(READ(p,n,"A") == SWEET_CE_BOOL_ABSENT);
    CHECK(READ(p,n,"") == NO);
    CHECK(READ(p,n,"a.") == NO);
    CHECK(READ(p,n,".a") == NO);
    CHECK(READ(p,n,"a\0") == NO);
    CHECK(sweet_entitlements_read_boolean(p,n,NULL,1) == NO);
    CHECK(sweet_entitlements_read_boolean(p,n,p,SIZE_MAX) == NO);
    for (size_t i = 0; i < n; ++i) {
        CHECK(bad(mixed,i));
        copy(p,mixed,n);
        p[7] = (uint8_t)i;
        CHECK(bad(p,i));
    }
    copy(p,mixed,n);
    p[n] = 0;
    CHECK(bad(p,n + 1));
    p[7]++;
    CHECK(bad(p,n + 1));
    p[9]++;
    CHECK(bad(p,n + 1));
    p[14]++;
    CHECK(bad(p,n + 1));
#define CORRUPT(index, val) do { copy(p,mixed,n); p[index] = val; CHECK(bad(p,n)); } while (0)
    CORRUPT(3,0x71); /* XML magic */
    CORRUPT(12,0);
    CORRUPT(13,0x31);
    CORRUPT(16,3); /* pair has a key, no value */
    CORRUPT(17,0x16);
    CORRUPT(19,0);
    CORRUPT(19,' ');
    CORRUPT(19,'.');
    CORRUPT(27,'a'); /* conflicting duplicate after a match */
    CORRUPT(27,'A'); /* out of order */
    CORRUPT(30,0x12);
    CORRUPT(57,0); /* invalid tail after a valid match */
    CHECK(primitive_tests() == 0);
    CHECK(limit_tests() == 0);
    return 0;
}
