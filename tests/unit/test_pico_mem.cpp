// test_pico_mem.cpp
// Unit tests for the memory allocator of the virtual machine

#include "pico_mem.h"

#include <cstdio>
#include <cstring>

static int passed = 0;
static int failed = 0;

static void check(bool condition, const char* name) {
    if (condition) {
        passed++;
        printf("PASS: %s\n", name);
    } else {
        failed++;
        printf("FAIL: %s\n", name);
    }
}

int main() {
    printf("Running Picotility memory tests\n");
    printf("=============================\n");

    // A fresh block is usable over its whole size
    char* block = static_cast<char*>(pico_mem_alloc(64));
    check(block != nullptr, "alloc_returns_block");
    if (block != nullptr) {
        memset(block, 'x', 64);
        bool filled = true;
        for (int i = 0; i < 64; i++) {
            if (block[i] != 'x') filled = false;
        }
        check(filled, "alloc_returns_writable_block");
        pico_mem_free(block);
    }

    // Growing a block keeps the old contents
    unsigned char* grown = static_cast<unsigned char*>(pico_mem_alloc(32));
    check(grown != nullptr, "alloc_for_realloc_returns_block");
    if (grown != nullptr) {
        memset(grown, 0x5A, 32);
        unsigned char* resized = static_cast<unsigned char*>(pico_mem_realloc(grown, 128));
        check(resized != nullptr, "realloc_growing_succeeds");
        if (resized != nullptr) {
            bool preserved = true;
            for (int i = 0; i < 32; i++) {
                if (resized[i] != 0x5A) preserved = false;
            }
            check(preserved, "realloc_growing_preserves_contents");
            memset(resized, 0xA5, 128);
            bool writable = true;
            for (int i = 0; i < 128; i++) {
                if (resized[i] != 0xA5) writable = false;
            }
            check(writable, "realloc_growing_returns_writable_block");
            pico_mem_free(resized);
        } else {
            pico_mem_free(grown);
        }
    }

    // Shrinking a block keeps the contents that fit
    unsigned char* shrunk = static_cast<unsigned char*>(pico_mem_alloc(64));
    check(shrunk != nullptr, "alloc_for_shrink_returns_block");
    if (shrunk != nullptr) {
        memset(shrunk, 0x33, 64);
        unsigned char* resized = static_cast<unsigned char*>(pico_mem_realloc(shrunk, 16));
        check(resized != nullptr, "realloc_shrinking_succeeds");
        if (resized != nullptr) {
            bool preserved = true;
            for (int i = 0; i < 16; i++) {
                if (resized[i] != 0x33) preserved = false;
            }
            check(preserved, "realloc_shrinking_preserves_contents");
            pico_mem_free(resized);
        } else {
            pico_mem_free(shrunk);
        }
    }

    // Freeing a null pointer does nothing
    pico_mem_free(nullptr);
    check(true, "free_null_is_noop");

    printf("\n=============================\n");
    printf("Results: %d passed, %d failed\n", passed, failed);

    return failed > 0 ? 1 : 0;
}
