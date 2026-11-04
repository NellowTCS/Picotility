// Picotility.cpp — PICO-8 Emulator for Tactility
// Converted from main.c to C++ class pattern

#include "Picotility.h"

#include "pico_lua_api.h"

#include <app/event.h>
#include <app/paths.h>
#include <app/scheduler.h>
#include <lvgl/devices/keyboard.h>
#include <lvgl/widgets/toolbar.h>
#include <tactility/delay.h>
#include <tactility/drivers/keyboard.h>
#include <tactility/drivers/trackball.h>
#include <tactility/memory.h>

#include <dirent.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#else
#include "FreeRTOS.h"
#include "task.h"
#endif

#define PICO_DEBUG 1

#if PICO_DEBUG
#define PICO_LOG(fmt, ...) printf("[PICO] " fmt "\n", ##__VA_ARGS__)
#else
#define PICO_LOG(fmt, ...) ((void)0)
#endif

/* ── Global instance pointer for static callbacks ────────────────────── */
static Picotility* g_instance = nullptr;

/* Log the memory situation of the device. The Lua state of a cart is the
   biggest allocation of the app, so the remaining headroom decides whether a
   cart can be started at all. */
static void logMemory(const char* where) {
    PICO_LOG("memory: %s - internal free %zu bytes, lua state %zu bytes (peak %zu)",
             where, memory_heap_free(), pico_lua_memory_used(), pico_lua_memory_peak());
    memory_log_stats();
}

/* How long a trackball direction stays held after the ball stopped moving. The
   trackball reports pulses and no position, so the direction has to be released
   by a timeout. */
static constexpr uint32_t TRACKBALL_HOLD_MS = 150;

/* ── Pre-computed PICO-8 palette in RGB565 for direct buffer writes ─── */
static const uint16_t pico_palette_565[16] = {
    0x0000, /*  0: black       */
    0x194A, /*  1: dark blue   */
    0x792A, /*  2: dark purple */
    0x042A, /*  3: dark green  */
    0xAA86, /*  4: brown       */
    0x5AA9, /*  5: dark gray   */
    0xC618, /*  6: light gray  */
    0xFFF5, /*  7: white       */
    0xF809, /*  8: red         */
    0xFD00, /*  9: orange      */
    0xFFA0, /* 10: yellow      */
    0x0706, /* 11: green       */
    0x2DFE, /* 12: blue        */
    0x83B3, /* 13: indigo      */
    0xFBB5, /* 14: pink        */
    0xFDEC, /* 15: peach       */
};

/* ── Key mapping ──────────────────────────────────────────────────────── */

/* Letters map to the same buttons in both key vocabularies. */
static uint8_t button_for_letter(uint32_t ch) {
    switch (ch) {
        case 'a': case 'A':
            return PICO_BTN_LEFT;
        case 'd': case 'D':
            return PICO_BTN_RIGHT;
        case 'w': case 'W':
            return PICO_BTN_UP;
        case 's': case 'S':
            return PICO_BTN_DOWN;
        /* O button (primary action) */
        case 'z': case 'Z': case 'c': case 'C': case 'n': case 'N':
            return PICO_BTN_O;
        /* X button (secondary action) */
        case 'x': case 'X': case 'v': case 'V': case 'm': case 'M':
            return PICO_BTN_X;
        /* Menu */
        case 'p': case 'P':
            return PICO_BTN_MENU;
        default:
            return 0;
    }
}

/* Keyboard devices deliver Unicode codepoints (see the CodePoint enum in
   tactility/drivers/keyboard.h). LVGL's internal LV_KEY_* sentinels never reach
   this path: their numeric values collide with real control codepoints, so a
   device key would be mistaken for an LVGL key. */
static uint8_t button_for_codepoint(uint32_t codepoint) {
    const uint8_t letter = button_for_letter(codepoint);
    if (letter != 0) {
        return letter;
    }
    switch (codepoint) {
        case CODEPOINT_ARROW_LEFT:
            return PICO_BTN_LEFT;
        case CODEPOINT_ARROW_RIGHT:
            return PICO_BTN_RIGHT;
        case CODEPOINT_ARROW_UP:
            return PICO_BTN_UP;
        case CODEPOINT_ARROW_DOWN:
            return PICO_BTN_DOWN;
        case CODEPOINT_ENTER:
            return PICO_BTN_O;
        default:
            return 0;
    }
}

/* ── Trackball mapping ────────────────────────────────────────────────── */

/* The trackball reports pulses instead of a position, so the direction of the
   movement decides which direction button is held. The dominant axis wins. */
static uint8_t trackball_direction(int32_t dx, int32_t dy) {
    const int32_t absDx = dx < 0 ? -dx : dx;
    const int32_t absDy = dy < 0 ? -dy : dy;
    if (absDx >= absDy) {
        if (dx > 0) return PICO_BTN_RIGHT;
        if (dx < 0) return PICO_BTN_LEFT;
        return 0;
    }
    if (dy > 0) return PICO_BTN_DOWN;
    if (dy < 0) return PICO_BTN_UP;
    return 0;
}

/* ── Input device discovery ───────────────────────────────────────────── */

struct InputDeviceList {
    Device* devices[PICOTILITY_MAX_INPUT_DEVICES];
    size_t count = 0;
};

/* Collects every started device of the type that is being iterated. The device
   reference is taken here so that the device stays alive while it is polled. */
static bool collect_started_device(Device* device, void* context) {
    auto* list = static_cast<InputDeviceList*>(context);
    if (!device_is_ready(device)) {
        return true;
    }
    if (list->count >= PICOTILITY_MAX_INPUT_DEVICES) {
        return false;
    }
    if (device_get(device) != ERROR_NONE) {
        return true;
    }
    list->devices[list->count++] = device;
    return true;
}

void Picotility::collectInputDevices() {
    releaseInputDevices();

    InputDeviceList keyboardList;
    device_for_each_of_type(&KEYBOARD_TYPE, &keyboardList, collect_started_device);
    for (size_t i = 0; i < keyboardList.count; i++) {
        keyboards[i].device = keyboardList.devices[i];
    }
    keyboardCount = keyboardList.count;

    InputDeviceList trackballList;
    device_for_each_of_type(&TRACKBALL_TYPE, &trackballList, collect_started_device);
    for (size_t i = 0; i < trackballList.count; i++) {
        trackballs[i].device = trackballList.devices[i];
    }
    trackballCount = trackballList.count;

    PICO_LOG("input: %zu keyboard(s), %zu trackball(s)", keyboardCount, trackballCount);
}

void Picotility::releaseInputDevices() {
    for (size_t i = 0; i < keyboardCount; i++) {
        if (keyboards[i].device != nullptr) {
            device_put(keyboards[i].device);
            keyboards[i].device = nullptr;
        }
    }
    keyboardCount = 0;

    for (size_t i = 0; i < trackballCount; i++) {
        if (trackballs[i].device != nullptr) {
            device_put(trackballs[i].device);
            trackballs[i].device = nullptr;
        }
    }
    trackballCount = 0;
}

void Picotility::setDeviceIndevsEnabled(bool enabled) {
    /* Disable all keypad indevs so LVGL never drains the polled device queues
       while the emulator task reads them directly. Trackball indevs are created
       as keypad-type in the firmware; keyboards too. Re-enable on return so the
       cart list remains navigable. */
    for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_KEYPAD) {
            lv_indev_enable(indev, enabled);
        }
    }
}

void Picotility::resetTrackballState() {
    for (size_t i = 0; i < trackballCount; i++) {
        trackballs[i].heldDirection = 0;
        trackballs[i].lastMoveTick = 0;
    }
    trackballClickPressed = false;
}

void Picotility::drainTrackballMovement() {
    for (size_t i = 0; i < trackballCount; i++) {
        int32_t dx = 0;
        int32_t dy = 0;
        trackball_read_delta(trackballs[i].device, &dx, &dy);
    }
}

void Picotility::pollInputDevices() {
    for (size_t i = 0; i < keyboardCount; i++) {
        KeyboardKeyData data {};
        while (keyboard_read_key(keyboards[i].device, &data) == ERROR_NONE && data.key != 0) {
            const uint8_t button = button_for_codepoint(data.key);
            if (button != 0) {
                pico_input_set_button(&vm.input, PICO_PLAYER_0, button, data.pressed);
            }
            if (!data.continue_reading) {
                break;
            }
        }
    }

    const uint32_t now = lv_tick_get();
    bool clickPressed = false;
    for (size_t i = 0; i < trackballCount; i++) {
        int32_t dx = 0;
        int32_t dy = 0;
        if (trackball_read_delta(trackballs[i].device, &dx, &dy) != ERROR_NONE) {
            continue;
        }

        bool pressed = false;
        if (trackball_get_button_pressed(trackballs[i].device, &pressed) == ERROR_NONE && pressed) {
            clickPressed = true;
        }

        /* A direction stays held until the ball comes to rest, which turns the
           trackball into a d-pad for games that expect a held direction. The
           button is only reported on a change of direction, so that a rolling
           ball does not produce a press edge in every frame. */
        const uint8_t direction = trackball_direction(dx, dy);
        if (direction != 0) {
            if (trackballs[i].heldDirection != direction) {
                if (trackballs[i].heldDirection != 0) {
                    pico_input_set_trackball_button(&vm.input, PICO_PLAYER_0,
                                                    trackballs[i].heldDirection, false);
                }
                trackballs[i].heldDirection = direction;
                pico_input_set_trackball_button(&vm.input, PICO_PLAYER_0, direction, true);
            }
            trackballs[i].lastMoveTick = now;
        } else if (trackballs[i].heldDirection != 0 &&
                   (now - trackballs[i].lastMoveTick) >= TRACKBALL_HOLD_MS) {
            pico_input_set_trackball_button(&vm.input, PICO_PLAYER_0,
                                            trackballs[i].heldDirection, false);
            trackballs[i].heldDirection = 0;
        }
    }

    /* The click is the primary action. It is only reported on a change, so that
       the press edge is not repeated every frame. */
    if (clickPressed != trackballClickPressed) {
        trackballClickPressed = clickPressed;
        pico_input_set_trackball_button(&vm.input, PICO_PLAYER_0, PICO_BTN_O, clickPressed);
    }
}

/* ── Shadow buffer for delta rendering ───────────────────────────────── */
static uint8_t prev_framebuffer[PICO_FRAMEBUFFER_SIZE];

/* ── Cart file management (file-scope statics) ───────────────────────── */

#define TACTILITY_DIR "/sdcard/tactility"
#define CART_DIR TACTILITY_DIR "/picotility"
#define APP_ID "me.nellowtcs.picotility"

static char** cart_paths = nullptr;
static int cart_count = 0;

static void free_cart_paths() {
    for (int i = 0; i < cart_count; i++) {
        free(cart_paths[i]);
    }
    free(cart_paths);
    cart_paths = nullptr;
    cart_count = 0;
}

static void ensure_cart_dir() {
    mkdir(TACTILITY_DIR, 0755);
    mkdir(CART_DIR, 0755);
}

/* Case-insensitive string compare */
static int ci_strcmp(const char* a, const char* b) {
    while (*a && *b) {
        int ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
        int cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

/* ── Canvas rendering ────────────────────────────────────────────────── */

void Picotility::renderDisplay(bool forceFull) {
    pico_ram_t* ram = &vm.ram;
    uint8_t* fb = ram->screen;

    /* Check if framebuffer changed at all (quick memcmp) */
    if (!forceFull && memcmp(fb, prev_framebuffer, PICO_FRAMEBUFFER_SIZE) == 0) {
        return;
    }

    if (!display) return;

    if (displayRow == nullptr || displayRowWidth != renderWidth ||
        sourceXMap == nullptr || sourceYMap == nullptr) return;

    if ((vm.frame_count % 60) == 0) {
        PICO_LOG("render: frame=%lu size=%dx%d offset=%d,%d full=%d",
                 (unsigned long)vm.frame_count, renderWidth, renderHeight,
                 displayOffsetX, displayOffsetY, forceFull ? 1 : 0);
    }

    /* Render in small bands. Four rows reduce native display calls by 4x
       while keeping the native buffer far below a full framebuffer. */
    const uint8_t* pal = ram->ds.screen_pal;
    bool dirtyBands[MAX_DISPLAY_BANDS] = {};
    for (int y = 0; y < CANVAS_H; y++) {
        const int band = y * renderHeight / CANVAS_H / DISPLAY_BUFFER_ROWS;
        for (int x = 0; x < CANVAS_W / 2; x++) {
            int index = y * (CANVAS_W / 2) + x;
            if (!forceFull && fb[index] == prev_framebuffer[index]) continue;
            prev_framebuffer[index] = fb[index];
            if (band >= 0 && band < MAX_DISPLAY_BANDS) {
                dirtyBands[band] = true;
            }
        }
    }
    for (int bandY = 0; bandY < renderHeight; bandY += DISPLAY_BUFFER_ROWS) {
        const int band = bandY / DISPLAY_BUFFER_ROWS;
        if (!forceFull && (band >= MAX_DISPLAY_BANDS || !dirtyBands[band])) continue;
        const int bandHeight = LV_MIN(DISPLAY_BUFFER_ROWS, renderHeight - bandY);
        for (int outputY = 0; outputY < bandHeight; outputY++) {
            const int sourceY = sourceYMap[bandY + outputY];
            for (int outputX = 0; outputX < renderWidth; outputX++) {
                const int sourceX = sourceXMap[outputX];
                const int sourceIndex = sourceY * (CANVAS_W / 2) + sourceX / 2;
                const uint8_t pixel = fb[sourceIndex];
                const uint8_t color = (sourceX & 1) ? (pixel >> 4) : (pixel & 0x0F);
                displayRow[outputY * renderWidth + outputX] = pico_palette_565[pal[color]];
            }
        }
        display_draw_bitmap(display, displayOffsetX, displayOffsetY + bandY,
                            displayOffsetX + renderWidth, displayOffsetY + bandY + bandHeight,
                            displayRow);
    }
}

/* ── Return to cart select screen ────────────────────────────────────── */

void Picotility::returnToMenu() {
    stopEmulationTask();
    pico_input_reset(&vm.input);
    resetTrackballState();
    /* Drain any pending keyboard events from the driver queue/state so that
       re-enabling LVGL indevs does not immediately repeat a stuck key press. */
    for (size_t i = 0; i < keyboardCount; i++) {
        for (int j = 0; j < 16; j++) {
            KeyboardKeyData data {};
            if (keyboard_read_key(keyboards[i].device, &data) != ERROR_NONE) {
                break;
            }
            if (data.key == 0 && !data.pressed) {
                break;
            }
        }
    }
    state = AppState::CartSelect;
    vm.state = PICO_VM_STOPPED;
    if (display && displayRow != nullptr) {
        memset(displayRow, 0, static_cast<size_t>(renderWidth) * DISPLAY_BUFFER_ROWS * sizeof(*displayRow));
        for (int y = 0; y < renderHeight; y += DISPLAY_BUFFER_ROWS) {
            const int bandHeight = LV_MIN(DISPLAY_BUFFER_ROWS, renderHeight - y);
            display_draw_bitmap(display, displayOffsetX, displayOffsetY + y,
                                displayOffsetX + renderWidth, displayOffsetY + y + bandHeight,
                                displayRow);
        }
    }

    if (canvas) lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    if (statusLabel) {
        lv_label_set_text(statusLabel, "Select a cart:");
        lv_obj_remove_flag(statusLabel, LV_OBJ_FLAG_HIDDEN);
    }

    /* The device indevs take over the input again. The movement that piled up
       while they were disabled is dropped, so that the first trackball event
       after the switch does not jump. */
    drainTrackballMovement();
    /* Re-enable after draining to avoid re-queuing release events awkwardly. */
    setDeviceIndevsEnabled(true);

    if (cartList) {
        lv_obj_remove_flag(cartList, LV_OBJ_FLAG_HIDDEN);
        lv_group_t* grp = lvgl_keyboard_get_app_group();
        if (grp) {
            lvgl_keyboard_set_active_group(grp);
            lv_group_add_obj(grp, cartList);
            lv_group_set_editing(grp, false);
            lv_group_focus_obj(cartList);
        }
    }
}

void Picotility::closeApp() {
    app_event_emit_close(app_scheduler_current_app_id());
}

/* ── Toolbar button callback — return to cart list ───────────────────── */

void Picotility::onCartSelectClicked(lv_event_t* e) {
    (void)e;
    if (!g_instance) return;
    if (g_instance->state == AppState::Running) {
        g_instance->returnToMenu();
    }
}

void Picotility::onNavigationClicked(lv_event_t* e) {
    (void)e;
    if (!g_instance) return;
    if (g_instance->state == AppState::Running) {
        g_instance->returnToMenu();
    } else {
        g_instance->closeApp();
    }
}

/* ── Dedicated VM task ───────────────────────────────────────────────── */

/* The stack of the VM task is allocated from the heap, because the static task
   API is not usable from an app: the size of StaticTask_t depends on the
   FreeRTOS configuration of the firmware, which differs from the configuration
   that the app is compiled against, so the firmware would write past the end of
   the task control block that the app provides. The heap has enough room for
   the stack, because the Lua state lives in external memory. */
static constexpr size_t EMU_TASK_STACK_SIZE = 16 * 1024;

void Picotility::emuTaskMain(void* context) {
    auto* self = static_cast<Picotility*>(context);
    PICO_LOG("task: started");
    while (!self->emuTaskStopRequested && self->state == AppState::Running) {
        const uint32_t started = lv_tick_get();
        self->pollInputDevices();
        pico_input_update(&self->vm.input);
        pico_vm_step(&self->vm);
        if (self->vm.state == PICO_VM_ERROR) {
            PICO_LOG("task: VM error: %s", pico_vm_get_error(&self->vm));
            break;
        }
        self->renderDisplay(false);

        const uint32_t fps = self->vm.target_fps > 0 ? self->vm.target_fps : PICO_FPS_DEFAULT;
        const uint32_t period = 1000 / fps;
        const uint32_t elapsed = lv_tick_get() - started;
        if (elapsed < period) delay_millis(period - elapsed);
        else taskYIELD();
    }
    PICO_LOG("task: stopped at frame=%lu", (unsigned long)self->vm.frame_count);
    self->emuTask = nullptr;
    vTaskDelete(nullptr);
}

void Picotility::stopEmulationTask() {
    if (emuTask == nullptr) return;
    emuTaskStopRequested = true;
    while (emuTask != nullptr) delay_millis(1);
}

/* ── Touch event handler ─────────────────────────────────────────────── */

void Picotility::onTouchEvent(lv_event_t* e) {
    if (!g_instance) return;
    if (g_instance->state != AppState::Running) return;

    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* indev = lv_indev_get_act();
    if (!indev) return;

    lv_point_t point;
    lv_indev_get_point(indev, &point);

    /* Convert screen coordinates to the centered square game area. */
    int16_t cx = point.x - g_instance->displayOffsetX;
    int16_t cy = point.y - g_instance->displayOffsetY;
    if (cx < 0 || cy < 0 || cx >= g_instance->renderWidth || cy >= g_instance->renderHeight) {
        pico_input_touch(&g_instance->vm.input, false, 0, 0);
        return;
    }
    cx = static_cast<int16_t>((cx * CANVAS_W) / g_instance->renderWidth);
    cy = static_cast<int16_t>((cy * CANVAS_H) / g_instance->renderHeight);

    bool pressed = (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING);
    pico_input_touch(&g_instance->vm.input, pressed, cx, cy);
}

/* ── Load and start a cart ───────────────────────────────────────────── */

void Picotility::startCartFromPath(const char* path) {
    PICO_LOG("startCart: loading %s", path);
    logMemory("before cart load");
    if (!pico_vm_load_cart(&vm, path)) {
        const char* err = pico_vm_get_error(&vm);
        PICO_LOG("startCart: load failed: %s", err ? err : "unknown");
        if (statusLabel) {
            if (err && err[0]) {
                lv_label_set_text_fmt(statusLabel, "Error: %s", err);
            } else {
                lv_label_set_text_fmt(statusLabel, "Failed: %s", path);
            }
        }
        return;
    }
    logMemory("after cart load");

    /* Start the VM */
    pico_vm_run(&vm);
    state = AppState::Running;
    PICO_LOG("startCart: running fps=%lu draw=%d update=%d update60=%d",
             (unsigned long)vm.target_fps, vm.has_draw ? 1 : 0,
             vm.has_update ? 1 : 0, vm.has_update60 ? 1 : 0);

    /* Hide cart list, show canvas */
    if (cartList) lv_obj_add_flag(cartList, LV_OBJ_FLAG_HIDDEN);
    if (statusLabel) lv_obj_add_flag(statusLabel, LV_OBJ_FLAG_HIDDEN);
    if (canvas) lv_obj_remove_flag(canvas, LV_OBJ_FLAG_HIDDEN);

    /* Isolate gameplay input from the app's navigation group. This prevents
       Tab/arrow keys from moving focus through the cart UI while playing. */
    lv_group_t* grp = gameGroup;
    if (grp) {
        lvgl_keyboard_set_active_group(grp);
        lv_group_add_obj(grp, canvas);
        lv_group_focus_obj(canvas);
        lv_group_set_editing(grp, true);
    }

    /* The emulator task reads the keyboard and trackball devices itself. Their
       LVGL indevs are disabled, because an enabled indev would drain the same
       device queue first and the game would never see the events. */
    collectInputDevices();
    pico_input_reset(&vm.input);
    resetTrackballState();
    drainTrackballMovement();
    setDeviceIndevsEnabled(false);

    /* Reset shadow buffer */
    memset(prev_framebuffer, 0xFF, sizeof(prev_framebuffer));
    if (displayRow != nullptr) {
        memset(displayRow, 0, static_cast<size_t>(renderWidth) * DISPLAY_BUFFER_ROWS * sizeof(*displayRow));
    }
    renderDisplay(false);

    emuTaskStopRequested = false;
    TaskHandle_t task = nullptr;
    if (xTaskCreate(emuTaskMain, "picotility_vm", EMU_TASK_STACK_SIZE / sizeof(StackType_t), this, 1, &task) != pdPASS) {
        PICO_LOG("task: failed to start");
        logMemory("after task creation failure");
        /* The cart is loaded, but there is no room for the task that runs it.
           Put the app back into the cart list and report the problem. */
        returnToMenu();
        if (statusLabel) {
            lv_label_set_text(statusLabel, "Error: not enough memory");
        }
        return;
    }
    emuTask = task;
    logMemory("after task creation");
}

/* ── Cart selected callback ──────────────────────────────────────────── */

void Picotility::onCartSelected(lv_event_t* e) {
    if (!g_instance) return;
    const char* path = (const char*)lv_event_get_user_data(e);
    if (!path) return;
    g_instance->startCartFromPath(path);
}

/* ── Build cart list from SD card ────────────────────────────────────── */

void Picotility::buildCartList(lv_obj_t* list) {
    free_cart_paths();

    /* Scan user-installed carts first. Packaged carts are scanned below. */
    ensure_cart_dir();
    char assetsDir[256] = {};
    bool hasPackagedAssets = app_paths_get_assets_directory(APP_ID, assetsDir, sizeof(assetsDir)) == ERROR_NONE;
    const char* directories[] = { CART_DIR, assetsDir };
    const int directoryCount = hasPackagedAssets ? 2 : 1;
    for (int directoryIndex = 0; directoryIndex < directoryCount; directoryIndex++) {
        char cartDirectory[320] = {};
        if (directoryIndex == 0) {
            snprintf(cartDirectory, sizeof(cartDirectory), "%s", directories[directoryIndex]);
        } else {
            snprintf(cartDirectory, sizeof(cartDirectory), "%s/carts", directories[directoryIndex]);
        }

        DIR* dir = opendir(cartDirectory);
        if (!dir) continue;
        struct dirent* entry;
        while ((entry = readdir(dir)) != nullptr) {
        const char* name = entry->d_name;
        size_t len = strlen(name);
        if (len < 4) continue;

        /* Accept .p8 and .p8.png extensions */
        bool valid = false;
        if (len >= 7 && ci_strcmp(&name[len - 7], ".p8.png") == 0) {
            valid = true;
        } else if (ci_strcmp(&name[len - 3], ".p8") == 0) {
            valid = true;
        }
        if (!valid) continue;

        /* Allocate path string */
        size_t path_len = strlen(cartDirectory) + 1 + len + 1;
        char* path = (char*)malloc(path_len);
        if (!path) break;
        snprintf(path, path_len, "%s/%s", cartDirectory, name);

        /* Grow the pointer array */
        char** tmp = (char**)realloc(cart_paths, sizeof(char*) * (cart_count + 1));
        if (!tmp) {
            free(path);
            break;
        }
        cart_paths = tmp;
        cart_paths[cart_count] = path;

        lv_obj_t* btn = lv_list_add_button(list, LV_SYMBOL_FILE, name);
        lv_obj_add_event_cb(btn, onCartSelected, LV_EVENT_CLICKED, path);
        cart_count++;
        }
        closedir(dir);
    }

    if (cart_count == 0) {
        lv_list_add_text(list, "No carts found");
        lv_list_add_text(list, "Put .p8/.p8.png in " CART_DIR "/");
    }
}

/* ── App lifecycle ───────────────────────────────────────────────────── */

void Picotility::onShow(AppInstanceId app, lv_obj_t* parent) {
    appInstanceId = app;
    PICO_LOG("lifecycle: onShow");
    g_instance = this;

    // Zero-init relevant state
    memset(&vm, 0, sizeof(vm));
    parentWidget = parent;
    state = AppState::CartSelect;
    canvas = nullptr;
    statusLabel = nullptr;
    cartList = nullptr;
    gameGroup = lv_group_create();
    emuTask = nullptr;
    emuTaskStopRequested = false;
    initialized = false;
    displayOffsetX = 0;
    displayOffsetY = 0;
    renderWidth = CANVAS_W;
    renderHeight = CANVAS_H;
    free(displayRow);
    displayRow = nullptr;
    displayRowWidth = 0;
    free(sourceXMap);
    sourceXMap = nullptr;
    free(sourceYMap);
    sourceYMap = nullptr;

    if (device_get_first_active_by_type(&DISPLAY_TYPE, &display) == ERROR_NONE) {
    }
    collectInputDevices();

    /* Initialize VM */
    if (!pico_vm_init(&vm)) {
        lv_obj_t* lbl = lv_label_create(parent);
        lv_label_set_text(lbl, "Failed to initialize PICO-8 VM");
        return;
    }
    logMemory("app start");
    initialized = true;

    lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);

    lv_obj_t* toolbar = lvgl_toolbar_create(parent, "Picotility");
    lvgl_toolbar_set_nav_action(toolbar, LV_SYMBOL_LEFT, onNavigationClicked, nullptr);

    /* Main content container */
    lv_obj_t* cont = lv_obj_create(parent);
    lv_obj_set_width(cont, LV_PCT(100));
    lv_obj_set_flex_grow(cont, 1);
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cont, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(cont, 2, 0);
    lv_obj_set_style_pad_gap(cont, 2, 0);
    lv_obj_remove_flag(cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(cont, 0, 0);

    /* Status label */
    statusLabel = lv_label_create(cont);
    lv_label_set_text(statusLabel, "Select a cart:");
    lv_obj_set_width(statusLabel, LV_PCT(100));
    lv_obj_set_style_text_font(statusLabel, lv_font_get_default(), 0);

    /* Cart list (visible in CartSelect state) */
    cartList = lv_list_create(cont);
    lv_obj_set_width(cartList, LV_PCT(100));
    lv_obj_set_flex_grow(cartList, 1);
    buildCartList(cartList);

    /* Transparent LVGL input surface; game pixels use the native display API. */
    canvas = lv_obj_create(cont);
    lv_obj_set_style_bg_opa(canvas, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(canvas, 0, 0);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(canvas, LV_PCT(100));
    lv_obj_set_flex_grow(canvas, 1);

    /* Touch input on canvas */
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_group_t* grp = lvgl_keyboard_get_app_group();
    if (grp) lv_group_add_obj(grp, canvas);
    lv_obj_add_event_cb(canvas, onTouchEvent, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(canvas, onTouchEvent, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(canvas, onTouchEvent, LV_EVENT_PRESSING, nullptr);

    lv_obj_add_flag(cartList, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_layout(canvas);
    lv_area_t canvasArea;
    lv_obj_get_coords(canvas, &canvasArea);
    const int availableWidth = LV_MAX(1, lv_area_get_width(&canvasArea));
    const int availableHeight = LV_MAX(1, lv_area_get_height(&canvasArea));
    const int squareSize = LV_MIN(availableWidth, availableHeight);
    renderWidth = squareSize;
    renderHeight = squareSize;
    displayOffsetX = canvasArea.x1 + (availableWidth - squareSize) / 2;
    displayOffsetY = canvasArea.y1 + (availableHeight - squareSize) / 2;
    sourceXMap = static_cast<uint16_t*>(malloc(static_cast<size_t>(renderWidth) * sizeof(uint16_t)));
    sourceYMap = static_cast<uint16_t*>(malloc(static_cast<size_t>(renderHeight) * sizeof(uint16_t)));
    if (sourceXMap != nullptr) {
        for (int x = 0; x < renderWidth; x++) sourceXMap[x] = (x * CANVAS_W) / renderWidth;
    }
    if (sourceYMap != nullptr) {
        for (int y = 0; y < renderHeight; y++) sourceYMap[y] = (y * CANVAS_H) / renderHeight;
    }
    if (display != nullptr) {
        displayRow = static_cast<uint16_t*>(calloc(
            static_cast<size_t>(renderWidth) * DISPLAY_BUFFER_ROWS, sizeof(uint16_t)));
        if (displayRow != nullptr) {
            displayRowWidth = renderWidth;
        }
    }
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(cartList, LV_OBJ_FLAG_HIDDEN);
    if (grp) {
        lv_group_add_obj(grp, cartList);
        lv_group_focus_obj(cartList);
        lv_group_set_editing(grp, false);
    }

    /* Seed random */
    srand((unsigned)lv_tick_get());
}

Picotility::Picotility(AppInstanceId app) : appInstanceId(app) {}

void Picotility::onHide() {
    PICO_LOG("lifecycle: onHide state=%d frame=%lu",
             (int)state, (unsigned long)vm.frame_count);

    stopEmulationTask();
    pico_input_reset(&vm.input);
    resetTrackballState();
    if (initialized) {
        pico_vm_shutdown(&vm);
        initialized = false;
    }
    if (display) {
        device_put(display);
        display = nullptr;
    }
    setDeviceIndevsEnabled(true);
    releaseInputDevices();
    if (gameGroup) {
        lvgl_keyboard_set_active_group(lvgl_keyboard_get_app_group());
        lv_group_delete(gameGroup);
        gameGroup = nullptr;
    }
    free(displayRow);
    displayRow = nullptr;
    displayRowWidth = 0;
    free_cart_paths();
    state = AppState::CartSelect;

    // Null all UI pointers (LVGL objects invalid after hide)
    canvas = nullptr;
    statusLabel = nullptr;
    cartList = nullptr;
    parentWidget = nullptr;

    g_instance = nullptr;
}

void Picotility::createWidgets(lv_obj_t* parent, void* userData) {
    auto* app = static_cast<Picotility*>(userData);
    app->onShow(app->appInstanceId, parent);
}

void Picotility::destroyWidgets(void* userData) {
    auto* app = static_cast<Picotility*>(userData);
    app->onHide();
}
