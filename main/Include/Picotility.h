// Picotility.h — PICO-8 Emulator app class for Tactility
#pragma once

#include <app/instance.h>
#include <lvgl.h>
#include <stddef.h>

extern "C" {
#include <tactility/device.h>
#include <tactility/drivers/display.h>
#include "pico_vm.h"
#include "pico_config.h"
}

#define CANVAS_W PICO_SCREEN_WIDTH   /* 128 */
#define CANVAS_H PICO_SCREEN_HEIGHT  /* 128 */

/** Maximum number of keyboards or trackballs that the emulator polls directly. */
constexpr size_t PICOTILITY_MAX_INPUT_DEVICES = 4;

class Picotility final {

private:
    enum class AppState {
        CartSelect,
        Running,
    };

    // Non-copyable, non-movable (raw pointers to LVGL objects)
    Picotility(const Picotility&) = delete;
    Picotility& operator=(const Picotility&) = delete;
    Picotility(Picotility&&) = delete;
    Picotility& operator=(Picotility&&) = delete;

    // VM
    pico_vm_t vm{};
    AppState state = AppState::CartSelect;
    bool initialized = false;

    // LVGL widgets (nulled in onHide, recreated in onShow)
    lv_obj_t* canvas = nullptr;
    lv_obj_t* statusLabel = nullptr;
    lv_obj_t* cartList = nullptr;
    lv_obj_t* parentWidget = nullptr;
    lv_group_t* gameGroup = nullptr;

    // Native display row buffer. The PICO framebuffer remains packed 4bpp in pico_ram_t.
    uint16_t* displayRow = nullptr;
    int displayRowWidth = 0;
    static constexpr int DISPLAY_BUFFER_ROWS = 16;
    static constexpr int MAX_DISPLAY_BANDS = (480 + DISPLAY_BUFFER_ROWS - 1) / DISPLAY_BUFFER_ROWS;
    int renderWidth = CANVAS_W;
    int renderHeight = CANVAS_H;
    uint16_t* sourceXMap = nullptr;
    uint16_t* sourceYMap = nullptr;
    Device* display = nullptr;
    int displayOffsetX = 0;
    int displayOffsetY = 0;

    /* Input devices that the emulator task polls directly. The LVGL indev of such a
       device is disabled while a cart runs: the indev's read callback drains the same
       device queue, so both consumers would compete for the same events. */
    struct DeviceSource {
        Device* device = nullptr;
        uint8_t heldDirection = 0;   // Direction currently held by this trackball
        uint32_t lastMoveTick = 0;    // Tick of this trackball's last movement pulse
    };

    DeviceSource keyboards[PICOTILITY_MAX_INPUT_DEVICES];
    size_t keyboardCount = 0;
    DeviceSource trackballs[PICOTILITY_MAX_INPUT_DEVICES];
    size_t trackballCount = 0;
    bool trackballClickPressed = false;

    void* emuTask = nullptr;
    volatile bool emuTaskStopRequested = false;
    AppInstanceId appInstanceId = 0;

    // Methods
    void renderDisplay(bool forceFull);
    void returnToMenu();
    void closeApp();
    void startCartFromPath(const char* path);
    void buildCartList(lv_obj_t* list);
    void stopEmulationTask();
    void collectInputDevices();
    void releaseInputDevices();
    void setDeviceIndevsEnabled(bool enabled);
    void pollInputDevices();
    void drainTrackballMovement();
    void resetTrackballState();

    // Static callbacks
    static void onCartSelectClicked(lv_event_t* e);
    static void onNavigationClicked(lv_event_t* e);
    static void emuTaskMain(void* context);
    static void onTouchEvent(lv_event_t* e);
    static void onCartSelected(lv_event_t* e);

public:
    explicit Picotility(AppInstanceId app);
    
    static void createWidgets(lv_obj_t* parent, void* userData);
    static void destroyWidgets(void* userData);
    void onShow(AppInstanceId app, lv_obj_t* parent);
    void onHide();
};
