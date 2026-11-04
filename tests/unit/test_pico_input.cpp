// Unit tests for the PICO-8 input layer.
//
// Verifies the button state machine that Lua carts observe through btn()/btnp():
//   btn()  - the button is held right now
//   btnp() - the button went down since the previous frame
//
// The tests drive the same entry points the emulator task uses: a key event is
// applied with pico_input_set_button() and the frame is closed with
// pico_input_update().

#include <cstdio>
#include <cstring>

extern "C" {
#include "pico_input.h"
#include "pico_ram.h"
}

static int passed = 0;
static int failed = 0;

#define CHECK(cond, msg)                                                    \
    do {                                                                     \
        if (cond) {                                                         \
            passed++;                                                        \
        } else {                                                             \
            failed++;                                                        \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg));           \
        }                                                                    \
    } while (0)

namespace {

struct Fixture {
    pico_ram_t ram {};
    pico_input_t input {};

    Fixture() {
        std::memset(&ram, 0, sizeof(ram));
        pico_input_init(&input, &ram);
    }
};

} // namespace

static void keyboard_press_reports_btnp_on_the_press_frame(Fixture& f) {
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, true);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "held button must read as btn()");
    CHECK(pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "fresh press must read as btnp()");
}

static void keyboard_hold_reports_btnp_only_on_the_first_frame(Fixture& f) {
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, true);
    pico_input_update(&f.input);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "held button must stay down");
    CHECK(!pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "held button must not repeat btnp()");
}

static void keyboard_release_clears_the_button(Fixture& f) {
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, true);
    pico_input_update(&f.input);
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, false);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "released button must clear btn()");
    CHECK(!pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "released button must not read as btnp()");
}

static void repeated_press_reports_of_a_held_key_do_not_repeat_btnp(Fixture& f) {
    // Keyboard drivers that report the state of a key repeat the press for as
    // long as the key is held. That must not turn into a press edge per frame.
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_update(&f.input);

    CHECK(pico_btnp(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "the first press must read as btnp()");

    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "the key must stay held");
    CHECK(!pico_btnp(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "a repeated press must not read as btnp()");
}

static void tap_within_a_single_frame_still_reports_btnp(Fixture& f) {
    // A press and release that both land between two frames must not be lost:
    // the emulated frame rate can drop below the keyboard event rate.
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_X, true);
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_X, false);
    pico_input_update(&f.input);

    CHECK(pico_btnp(&f.input, PICO_BTN_X, PICO_PLAYER_0), "sub-frame tap must still read as btnp()");

    pico_input_update(&f.input);
    CHECK(!pico_btnp(&f.input, PICO_BTN_X, PICO_PLAYER_0), "sub-frame tap must not repeat btnp()");
    CHECK(!pico_btn(&f.input, PICO_BTN_X, PICO_PLAYER_0), "sub-frame tap must not stay held");
}

static void simultaneous_keys_are_tracked_independently(Fixture& f) {
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, true);
    pico_input_update(&f.input);

    CHECK(pico_btnp(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "left must read as btnp()");
    CHECK(pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "o must read as btnp()");
    CHECK(!pico_btn(&f.input, PICO_BTN_RIGHT, PICO_PLAYER_0), "right must stay up");

    // Releasing one key must not clear the other.
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, false);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "left must clear after release");
    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "o must stay held");
}

static void release_of_a_key_never_held_does_not_trigger_btnp(Fixture& f) {
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_DOWN, false);
    pico_input_update(&f.input);

    CHECK(!pico_btnp(&f.input, PICO_BTN_DOWN, PICO_PLAYER_0), "stray release must not read as btnp()");
    CHECK(!pico_btn(&f.input, PICO_BTN_DOWN, PICO_PLAYER_0), "stray release must not read as btn()");
}

static void reset_clears_every_button(Fixture& f) {
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_UP, true);
    pico_input_update(&f.input);
    pico_input_reset(&f.input);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_UP, PICO_PLAYER_0), "reset must clear btn()");
    CHECK(!pico_btnp(&f.input, PICO_BTN_UP, PICO_PLAYER_0), "reset must clear btnp()");
}

static void hardware_register_mirrors_the_held_buttons(Fixture& f) {
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_RIGHT, true);
    pico_input_update(&f.input);

    CHECK((f.ram.hw.btn[PICO_PLAYER_0] & PICO_BTN_RIGHT) != 0, "hw.btn must mirror the held state");

    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_RIGHT, false);
    pico_input_update(&f.input);

    CHECK((f.ram.hw.btn[PICO_PLAYER_0] & PICO_BTN_RIGHT) == 0, "hw.btn must clear the released state");
}

static void touch_press_reports_btnp_on_the_press_frame(Fixture& f) {
    pico_input_setup_touch(&f.input, 128, 128);

    // Land inside the on-screen O button (right side, lower half).
    pico_input_touch(&f.input, true, 96, 96);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "touch must hold the O button");
    CHECK(pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "touch must read as btnp()");

    pico_input_touch(&f.input, false, 96, 96);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "touch release must clear the O button");
}

static void touch_tap_within_a_single_frame_still_reports_btnp(Fixture& f) {
    pico_input_setup_touch(&f.input, 128, 128);

    pico_input_touch(&f.input, true, 96, 96);
    pico_input_touch(&f.input, false, 96, 96);
    pico_input_update(&f.input);

    CHECK(pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "sub-frame touch tap must read as btnp()");
    CHECK(!pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "sub-frame touch tap must not stay held");
}

static void repeated_touch_reports_do_not_repeat_btnp(Fixture& f) {
    pico_input_setup_touch(&f.input, 128, 128);

    // The touch events repeat while the finger rests on the screen.
    pico_input_touch(&f.input, true, 96, 96);
    pico_input_update(&f.input);

    CHECK(pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "the first touch must read as btnp()");

    pico_input_touch(&f.input, true, 96, 96);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "the button must stay held");
    CHECK(!pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "a repeated touch must not read as btnp()");
}

static void keyboard_and_touch_are_tracked_independently(Fixture& f) {
    pico_input_setup_touch(&f.input, 128, 128);

    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_touch(&f.input, true, 96, 96);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "keyboard button must stay held");
    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "touch button must stay held");

    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, false);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "keyboard release must clear its button");
    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "touch button must survive a keyboard release");
}

static void trackball_press_reports_btnp_on_the_press_frame(Fixture& f) {
    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, true);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "held trackball button must read as btn()");
    CHECK(pico_btnp(&f.input, PICO_BTN_O, PICO_PLAYER_0), "fresh trackball press must read as btnp()");
}

static void trackball_release_clears_the_button(Fixture& f) {
    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_UP, true);
    pico_input_update(&f.input);
    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_UP, false);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_UP, PICO_PLAYER_0), "released trackball button must clear btn()");
    CHECK(!pico_btnp(&f.input, PICO_BTN_UP, PICO_PLAYER_0), "released trackball button must not read as btnp()");
}

static void repeated_trackball_press_reports_do_not_repeat_btnp(Fixture& f) {
    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_update(&f.input);

    CHECK(pico_btnp(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "the first press must read as btnp()");

    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "the button must stay held");
    CHECK(!pico_btnp(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "a repeated press must not read as btnp()");
}

static void trackball_and_keyboard_are_tracked_independently(Fixture& f) {
    // The trackball and the keyboard map different keys onto the same button.
    // Releasing one of them must not clear the button of the other.
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, true);
    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, true);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "button must be held by both sources");

    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, false);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "trackball release must not clear the keyboard button");

    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_O, false);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_O, PICO_PLAYER_0), "button must clear once every source released it");
}

static void trackball_direction_does_not_clear_the_keyboard_direction(Fixture& f) {
    // The trackball holds a direction for as long as the ball rolls, which
    // overlaps with a direction key that is held at the same time.
    pico_input_set_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, true);
    pico_input_update(&f.input);

    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_LEFT, false);
    pico_input_update(&f.input);

    CHECK(pico_btn(&f.input, PICO_BTN_LEFT, PICO_PLAYER_0), "trackball release must not clear the keyboard direction");
}

static void reset_clears_the_trackball_buttons(Fixture& f) {
    pico_input_set_trackball_button(&f.input, PICO_PLAYER_0, PICO_BTN_DOWN, true);
    pico_input_update(&f.input);
    pico_input_reset(&f.input);
    pico_input_update(&f.input);

    CHECK(!pico_btn(&f.input, PICO_BTN_DOWN, PICO_PLAYER_0), "reset must clear the trackball button");
    CHECK(!pico_btnp(&f.input, PICO_BTN_DOWN, PICO_PLAYER_0), "reset must clear the trackball btnp()");
}

int main() {
    printf("Running Picotility input tests\n");
    printf("=============================\n");

    {
        Fixture f;
        keyboard_press_reports_btnp_on_the_press_frame(f);
    }
    {
        Fixture f;
        keyboard_hold_reports_btnp_only_on_the_first_frame(f);
    }
    {
        Fixture f;
        keyboard_release_clears_the_button(f);
    }
    {
        Fixture f;
        repeated_press_reports_of_a_held_key_do_not_repeat_btnp(f);
    }
    {
        Fixture f;
        tap_within_a_single_frame_still_reports_btnp(f);
    }
    {
        Fixture f;
        simultaneous_keys_are_tracked_independently(f);
    }
    {
        Fixture f;
        release_of_a_key_never_held_does_not_trigger_btnp(f);
    }
    {
        Fixture f;
        reset_clears_every_button(f);
    }
    {
        Fixture f;
        hardware_register_mirrors_the_held_buttons(f);
    }
    {
        Fixture f;
        touch_press_reports_btnp_on_the_press_frame(f);
    }
    {
        Fixture f;
        touch_tap_within_a_single_frame_still_reports_btnp(f);
    }
    {
        Fixture f;
        repeated_touch_reports_do_not_repeat_btnp(f);
    }
    {
        Fixture f;
        keyboard_and_touch_are_tracked_independently(f);
    }
    {
        Fixture f;
        trackball_press_reports_btnp_on_the_press_frame(f);
    }
    {
        Fixture f;
        trackball_release_clears_the_button(f);
    }
    {
        Fixture f;
        repeated_trackball_press_reports_do_not_repeat_btnp(f);
    }
    {
        Fixture f;
        trackball_and_keyboard_are_tracked_independently(f);
    }
    {
        Fixture f;
        trackball_direction_does_not_clear_the_keyboard_direction(f);
    }
    {
        Fixture f;
        reset_clears_the_trackball_buttons(f);
    }

    printf("\nResults: %d passed, %d failed\n", passed, failed);
    return failed > 0 ? 1 : 0;
}
