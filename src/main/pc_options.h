// The port's settings screen (pc_options.cpp, docs/options.md).
#pragma once

#include <string>

namespace swvpc {

// aurora's ImGui init callback: adds the fonts the screen uses. Call with the ImGui context current.
void ui_init_fonts();
// false: no screen at all (Null backend).
void ui_set_enabled(bool on);
// The game version this run uses (for the "takes effect at the next start" note).
void ui_set_running_version(const std::string& v);
// The per-frame callback for swv_gfx_set_ui_callback: draws, returns non-zero while the screen holds the game.
int ui_frame();
bool ui_is_open();
// From the key handler (any thread): F1 opens / closes, Esc closes, F11 / Alt+Enter switch the display mode.
void ui_request_toggle();
// What "Exit game" calls after the question was answered with Yes and the settings were written: the same thing
// the window's close button does.
void ui_set_exit_callback(void (*fn)());
// DEV (--save-test exit): the open screen closes and exits as if "Exit game" had been confirmed.
void ui_dev_request_exit();
void ui_request_close();
void request_fullscreen_toggle();

}  // namespace swvpc
