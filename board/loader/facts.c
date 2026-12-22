/* Pure data decoding. No system-register access or platform calls. */
#include "facts.h"

static unsigned field4(uint64_t word, unsigned shift)
{
    return (unsigned)((word >> shift) & UINT64_C(15));
}

static struct sweet_auth_fact auth(unsigned q5, unsigned imp, unsigned q3,
                                   unsigned max_encoding)
{
    struct sweet_auth_fact result = {0};
    if (q5 > max_encoding || imp > max_encoding || q3 > max_encoding) {
        result.state = SWEET_FACT_RESERVED;
    } else if ((q5 && imp) || (q5 && q3) || (imp && q3)) {
        result.state = SWEET_FACT_CONFLICT;
    } else if (!(q5 | imp | q3)) {
        result.state = SWEET_FACT_NO;
    } else {
        result.state = SWEET_FACT_YES;
        result.kind = q5 ? SWEET_AUTH_QARMA5 :
                      imp ? SWEET_AUTH_IMPLEMENTATION_DEFINED : SWEET_AUTH_QARMA3;
        result.encoding = q5 | imp | q3;
    }
    return result;
}

static enum sweet_fact_state covers(unsigned bits, uint64_t end)
{
    /* All decoded widths are in [32,56]. Equality is valid for an
     * exclusive end. No addition or rounding of the input occurs. */
    return end <= (UINT64_C(1) << bits) ? SWEET_FACT_YES : SWEET_FACT_NO;
}

void sweet_cpu_facts(const struct sweet_cpu_snapshot *snapshot,
                     uint64_t required_end, struct sweet_cpu_facts *out)
{
    if (!out) return;
    *out = (struct sweet_cpu_facts){0};
    if (!required_end) {
        out->end_fits_pa = out->end_fits_16k = SWEET_FACT_INVALID;
    }
    if (!snapshot) return;
    const unsigned present = snapshot->available;
    if (present & ~(unsigned)SWEET_ID_ALL) {
        out->address.state = out->generic.state = SWEET_FACT_INVALID;
        out->granule16 = out->pa_range = SWEET_FACT_INVALID;
        out->end_fits_pa = out->end_fits_16k = SWEET_FACT_INVALID;
        return;
    }
    const unsigned both = SWEET_ID_ISAR1 | SWEET_ID_ISAR2;
    if ((present & both) == both) {
        const uint64_t a = snapshot->isar1, b = snapshot->isar2;
        out->address = auth(field4(a,4), field4(a,8), field4(b,12), 6);
        out->generic = auth(field4(a,24), field4(a,28), field4(b,8), 1);
    }
    if (!(present & SWEET_ID_MMFR0)) return;

    static const unsigned widths[] = {32,36,40,42,44,48,52,56};
    const unsigned pa = field4(snapshot->mmfr0,0);
    const unsigned granule = field4(snapshot->mmfr0,20);
    out->granule16 = granule == 0 ? SWEET_FACT_NO :
                     granule <= 2 ? SWEET_FACT_YES : SWEET_FACT_RESERVED;
    if (pa >= sizeof(widths) / sizeof(widths[0])) {
        out->pa_range = SWEET_FACT_RESERVED;
        if (required_end) out->end_fits_pa = out->end_fits_16k = SWEET_FACT_RESERVED;
        return;
    }
    out->pa_range = SWEET_FACT_YES;
    out->pa_bits = widths[pa];
    if (required_end) out->end_fits_pa = covers(out->pa_bits, required_end);
    if (out->granule16 != SWEET_FACT_YES) {
        if (required_end) out->end_fits_16k = out->granule16;
        return;
    }

    /* Stage 1 with conventional 64-bit descriptors. LPA2 increases
     * the representable ceiling, and the PE's PA bound still applies. */
    const unsigned limit = granule == 2 ? 52u : 48u;
    out->output16_bits = out->pa_bits < limit ? out->pa_bits : limit;
    if (required_end) out->end_fits_16k = covers(out->output16_bits, required_end);
}
