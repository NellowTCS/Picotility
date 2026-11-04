// pico_mem.h
// Memory allocation for the PICO-8 virtual machine

#ifndef PICO_MEM_H
#define PICO_MEM_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Allocates memory for the virtual machine, preferring external memory (PSRAM).
//
// The Lua state of a full-size cart is built from many small blocks and needs
// roughly 100 KB in total, which does not fit next to the firmware, the app
// and its user interface in the internal RAM of the device. External memory is
// preferred, internal RAM is the fallback.
//
// Returns NULL when the allocation fails.
void* pico_mem_alloc(size_t size);

// Resizes a block that was allocated by pico_mem_alloc() or pico_mem_realloc(),
// preferring external memory. The contents are preserved up to the smaller of
// the old and the new size.
//
// Returns NULL when the allocation fails, in which case ptr is left untouched.
void* pico_mem_realloc(void* ptr, size_t size);

// Frees a block that was allocated by pico_mem_alloc() or pico_mem_realloc().
// Passing NULL is a no-op.
void pico_mem_free(void* ptr);

#ifdef __cplusplus
}
#endif

#endif // PICO_MEM_H
