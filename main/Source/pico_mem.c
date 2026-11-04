// pico_mem.c
// Memory allocation for the PICO-8 virtual machine

#include "pico_mem.h"

#ifdef ESP_PLATFORM

#include <tactility/memory.h>

// External memory (PSRAM) is preferred, not required: on a device without
// external memory, or when it is exhausted, the allocation falls back to
// internal RAM. This is the same policy that the firmware uses for LVGL.
static const struct MemoryPolicy PICO_MEMORY_POLICY = {
    .required = 0,
    .desired = MEMORY_CAPABILITY_EXTERNAL,
    .alignment = 0,
};

void* pico_mem_alloc(size_t size) {
    return memory_alloc_with_policy(size, &PICO_MEMORY_POLICY);
}

void* pico_mem_realloc(void* ptr, size_t size) {
    return memory_realloc_with_policy(ptr, size, &PICO_MEMORY_POLICY);
}

void pico_mem_free(void* ptr) {
    memory_free(ptr);
}

#else

#include <stdlib.h>

void* pico_mem_alloc(size_t size) {
    return malloc(size);
}

void* pico_mem_realloc(void* ptr, size_t size) {
    return realloc(ptr, size);
}

void pico_mem_free(void* ptr) {
    free(ptr);
}

#endif // ESP_PLATFORM
