// test_lua_memory.cpp
// Measures the memory that the Lua state of a cart needs.
//
// The state of a full-size cart is built from many small blocks. On the device
// it is placed in external memory (PSRAM), because the internal RAM of the
// device is too small for it next to the firmware and the app. This test
// reports the size of the state on the host, so that a change that makes the
// state grow can be spotted before it slows the emulation down on the device.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>
#include <unistd.h>
#include <libgen.h>

extern "C" {
#include "pico_vm.h"
#include "pico_lua_api.h"
}

/* The Lua state of the largest cart must stay well below the size of the
   external memory of the device, so that it fits without problems and the
   emulation stays fast. */
static const size_t LUA_STATE_BUDGET = 384 * 1024;

/* Number of frames that are run to let the garbage collector do its work. */
static const int FRAMES = 60;

static char base_path[PATH_MAX];

static void resolveBasePath(const char* argv0) {
    char exe_path[PATH_MAX];
    char exe_dir[PATH_MAX];

    if (argv0 != nullptr && realpath(argv0, exe_path) != nullptr) {
        strcpy(exe_dir, dirname(exe_path));
        char* dir_name = basename(exe_dir);
        if (strcmp(dir_name, "build") == 0) {
            char* tests_dir = dirname(exe_dir);
            strcpy(base_path, dirname(tests_dir));
        } else {
            strcpy(base_path, dirname(exe_dir));
        }
    } else if (getcwd(base_path, sizeof(base_path)) == nullptr) {
        base_path[0] = '\0';
    }
}

int main(int argc, char** argv) {
    const char* cart = argc > 1 ? argv[1] : "carts/Celeste.p8.png";

    resolveBasePath(argv[0]);

    char cart_path[PATH_MAX];
    snprintf(cart_path, sizeof(cart_path), "%s/%s", base_path, cart);

    printf("Running Picotility Lua memory test\n");
    printf("=============================\n");
    printf("Cart: %s\n\n", cart_path);

    pico_vm_t vm;
    if (!pico_vm_init(&vm)) {
        printf("FAIL: could not initialize the VM: %s\n", pico_vm_get_error(&vm));
        return 1;
    }

    const size_t emptyState = pico_lua_memory_used();
    printf("empty Lua state            : %zu bytes\n", emptyState);

    if (!pico_vm_load_cart(&vm, cart_path)) {
        printf("FAIL: could not load the cart: %s\n", pico_vm_get_error(&vm));
        pico_vm_shutdown(&vm);
        return 1;
    }

    const size_t loadedState = pico_lua_memory_used();
    printf("Lua state with the cart    : %zu bytes\n", loadedState);

    pico_vm_run(&vm);
    for (int i = 0; i < FRAMES; i++) {
        pico_vm_step(&vm);
    }

    const size_t used = pico_lua_memory_used();
    const size_t peak = pico_lua_memory_peak();
    printf("Lua state after %d frames  : %zu bytes\n", FRAMES, used);
    printf("peak of the Lua state      : %zu bytes\n", peak);

    pico_vm_shutdown(&vm);

    const size_t afterShutdown = pico_lua_memory_used();
    printf("Lua state after the shutdown: %zu bytes\n", afterShutdown);

    printf("\n=============================\n");

    bool ok = true;

    if (peak > LUA_STATE_BUDGET) {
        printf("FAIL: the Lua state needs %zu bytes, the budget is %zu bytes\n",
               peak, LUA_STATE_BUDGET);
        ok = false;
    } else {
        printf("PASS: the Lua state stays within the budget of %zu bytes\n",
               LUA_STATE_BUDGET);
    }

    if (afterShutdown != 0) {
        printf("FAIL: %zu bytes are still allocated after the shutdown\n", afterShutdown);
        ok = false;
    } else {
        printf("PASS: the Lua state releases all of its memory\n");
    }

    return ok ? 0 : 1;
}
