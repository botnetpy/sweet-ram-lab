/* Small, non-recursive parser for one restricted Apple DER wire profile.
 * It neither consumes nor emulates the private CoreEntitlements V2 API. */
#include "sweet_entitlements.h"

enum {
    CE_MAX_BLOB = 65535, CE_MAX_PAIRS = 64, CE_MAX_KEY = 127,
    CE_MAX_TEXT = 1024, CE_MAX_ITEMS = 32,
    CE_BOOL = 0x01, CE_INTEGER = 0x02, CE_STRING = 0x0c,
    CE_SEQUENCE = 0x30, CE_APPLICATION = 0x70, CE_DICTIONARY = 0xb0
};

struct span {
    const uint8_t *p;
    size_t n;
};

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/* Require a short tag and the shortest definite length. At the chosen
 * blob limit a canonical length needs at most two payload octets. */
static int take(struct span *source, uint8_t tag, struct span *value)
{
    if (source->n < 2 || source->p[0] != tag || (tag & 31u) == 31u) return 0;
    size_t h = 2, n = source->p[1];
    if (n == 0x81) {
        if (source->n < 3 || source->p[2] < 128) return 0;
        h = 3;
        n = source->p[2];
    } else if (n == 0x82) {
        if (source->n < 4 || !source->p[2]) return 0;
        h = 4;
        n = ((size_t)source->p[2] << 8) | source->p[3];
    } else if (n >= 128) {
        return 0;
    }
    if (n > source->n - h) return 0;
    value->p = source->p + h;
    value->n = n;
    source->p = value->p + n;
    source->n -= h + n;
    return 1;
}

/* Restrict keys to ASCII. Strict byte-order progression excludes duplicate
 * keys, including a shorter prefix appearing after a longer key. */
static int key_ok(struct span key, struct span prev)
{
    if (!key.n || key.n > CE_MAX_KEY) return 0;
    for (size_t i = 0; i < key.n; ++i) {
        uint8_t c = key.p[i];
        if (c == '.') {
            if (!i || i + 1 == key.n || key.p[i - 1] == '.') return 0;
        } else if (!(c == '-' || c == '_' || (c >= '0' && c <= '9') ||
                     (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) {
            return 0;
        }
    }
    for (size_t i = 0; i < prev.n && i < key.n; ++i) {
        if (prev.p[i] != key.p[i]) return prev.p[i] < key.p[i];
    }
    return prev.n < key.n;
}

static int text_ok(struct span v)
{
    if (!v.n || v.n > CE_MAX_TEXT) return 0;
    for (size_t i = 0; i < v.n; ++i) {
        if (v.p[i] < 0x20 || v.p[i] > 0x7e) return 0;
    }
    return 1;
}

static int value_ok(struct span pair, int *lookup)
{
    struct span v;
    if (!pair.n) return 0;
    uint8_t tag = pair.p[0];
    if (!take(&pair, tag, &v) || pair.n) return 0;
    if (lookup && tag != CE_BOOL) return 0;
    switch (tag) {
    case CE_BOOL:
        if (v.n != 1 || (v.p[0] != 0 && v.p[0] != 0xff)) return 0;
        if (lookup) *lookup = v.p[0] ? SWEET_CE_BOOL_TRUE : SWEET_CE_BOOL_FALSE;
        return 1;
    case CE_INTEGER:
        /* Signed two's complement, at most 64 bits, minimal sign extension. */
        if (!v.n || v.n > 8) return 0;
        if (v.n == 1) return 1;
        if (v.p[0] == 0 && !(v.p[1] & 0x80u)) return 0;
        if (v.p[0] == 0xff && (v.p[1] & 0x80u)) return 0;
        return 1;
    case CE_STRING:
        return text_ok(v);
    case CE_SEQUENCE: {
        size_t items = 0;
        while (v.n) {
            struct span text;
            if (++items > CE_MAX_ITEMS || !take(&v, CE_STRING, &text) ||
                !text_ok(text)) return 0;
        }
        return items != 0;
    }
    default:
        return 0;
    }
}

static int same(struct span a, struct span b)
{
    if (a.n != b.n) return 0;
    for (size_t i = 0; i < a.n; ++i) {
        if (a.p[i] != b.p[i]) return 0;
    }
    return 1;
}

static int inspect(const uint8_t *blob, size_t bytes, int empty_only,
                   const struct span *query)
{
    if (!blob || bytes < 15 || bytes > CE_MAX_BLOB ||
        be32(blob) != UINT32_C(0xfade7172) || be32(blob + 4) != bytes)
        return SWEET_CE_REJECTED;
    struct span wire = {blob + 8, bytes - 8}, root, version, dict;
    if (!take(&wire, CE_APPLICATION, &root) || wire.n ||
        !take(&root, CE_INTEGER, &version) || version.n != 1 || version.p[0] != 1 ||
        !take(&root, CE_DICTIONARY, &dict) || root.n || (empty_only && dict.n))
        return SWEET_CE_REJECTED;
    struct span previous = {NULL, 0};
    int result = query ? SWEET_CE_BOOL_ABSENT : SWEET_CE_STRUCTURE_ONLY;
    size_t pairs = 0;
    while (dict.n) {
        struct span pair, key;
        if (++pairs > CE_MAX_PAIRS || !take(&dict, CE_SEQUENCE, &pair) ||
            !take(&pair, CE_STRING, &key) || !key_ok(key, previous) ||
            !value_ok(pair, query && same(key, *query) ? &result : NULL))
            return SWEET_CE_REJECTED;
        previous = key;
    }
    return result;
}

int sweet_entitlements_check(const uint8_t *blob, size_t bytes)
{
    return inspect(blob, bytes, 0, NULL);
}

int sweet_entitlements_check_empty(const uint8_t *blob, size_t bytes)
{
    return inspect(blob, bytes, 1, NULL);
}

int sweet_entitlements_read_boolean(const uint8_t *blob, size_t bytes,
                                    const uint8_t *key, size_t key_bytes)
{
    struct span query = {key, key_bytes}, none = {NULL, 0};
    if (!key || !key_ok(query, none)) return SWEET_CE_REJECTED;
    return inspect(blob, bytes, 0, &query);
}
