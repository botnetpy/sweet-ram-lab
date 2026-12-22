#ifndef SWEET_GATE_H
#define SWEET_GATE_H
#include <stdint.h>
/* Supplemental confirmation at three ordered points in XNU startup. */
int sweet_gate_entry(uint64_t entry);
int sweet_gate_lock(void);
int sweet_gate_root(uint64_t base, uint64_t bytes, uint64_t start, uint64_t end);
#endif
