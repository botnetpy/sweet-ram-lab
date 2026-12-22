#ifndef SWEET_HOST_TEST
#error Host-only page transaction tests
#endif
#include "pages.h"
#include <stdio.h>
#include <stdlib.h>

#define BASE UINT64_C(0x100004000)
#define SIZE UINT64_C(0x4000)
#define TICKET UINT64_C(0x200000001)

static unsigned requests, proofs, fault, checks;
static uint64_t addr, bytes;
static enum sweet_page_op expected;
static unsigned writing;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr,"pages line %d\n",__LINE__); abort(); } } while (0)

int sweet_vendor_change_pages(enum sweet_page_op op, uint64_t a, uint64_t n,
                              unsigned w, uint64_t *result)
{
    CHECK(op == expected && a == addr && n == bytes && w == writing);
    CHECK(*result == 0 && !requests && !proofs);
    ++requests;
    if (fault != 1) *result = TICKET;
    return fault == 2 ? -1 : fault == 3 ? 1 : 0;
}
int sweet_vendor_check_pages(enum sweet_page_op op, uint64_t a, uint64_t n,
                             unsigned w, uint64_t ticket)
{
    CHECK(op == expected && a == addr && n == bytes && w == writing);
    CHECK(ticket == TICKET && requests == 1 && !proofs);
    ++proofs;
    return fault == 4 ? -1 : fault == 5 ? 1 : 0;
}
static void valid(enum sweet_page_op op, uint64_t a, uint64_t n, unsigned w)
{
    expected = op;
    addr = a;
    bytes = n;
    writing = w;
    for (fault = 0; fault <= 5; ++fault) {
        requests = proofs = 0;
        CHECK(sweet_checked_pages(op,a,n,w) == (fault == 0));
        CHECK(requests == 1 && proofs == (fault == 0 || fault >= 4));
    }
}
int main(void)
{
    for (unsigned i = 1; i <= 4; ++i) {
        enum sweet_page_op op = (enum sweet_page_op)i;
        requests = proofs = 0;
        CHECK(!sweet_checked_pages(op,0,SIZE,0));
        CHECK(!sweet_checked_pages(op,BASE,0,0));
        CHECK(!sweet_checked_pages(op,UINT64_MAX-SIZE+1,SIZE,0));
        CHECK(!sweet_checked_pages(op,BASE,SIZE,2));
        if (i <= 2) {
            CHECK(!sweet_checked_pages(op,BASE,SIZE,1));
        } else {
            CHECK(!sweet_checked_pages(op,BASE+1,SIZE,0));
            CHECK(!sweet_checked_pages(op,BASE,SIZE-1,0));
        }
        CHECK(!requests && !proofs);
        valid(op,BASE,SIZE,0);
        if (i <= 2) valid(op,BASE+1,4,0);
        else valid(op,BASE,2*SIZE,1);
    }
    requests = proofs = 0;
    CHECK(!sweet_checked_pages((enum sweet_page_op)0,BASE,SIZE,0));
    CHECK(!sweet_checked_pages((enum sweet_page_op)5,BASE,SIZE,0));
    CHECK(!requests && !proofs);
    printf("SWEET page transaction checks passed %u assertions, synthetic only\n",checks);
    return 0;
}
