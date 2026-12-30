// Pre-launch settings menu (Nixxes-style launcher, runtime/launcher_win.c on Windows).
// Runs in main() after mem_init() reads dkb.ini and before rt_boot() initializes Vulkan or loads the game, so every
// restart-required setting (resolution, upscaler, FPS cap, performance flags, etc.) takes effect on the very launch.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// 1 when the pre-launch menu should appear before booting the game. Skips automatically on headless/automated/scripted
// runs unless force_show (--launcher) is set; holding Shift at launch opens it even when launcher = 0 in dkb.ini.
int launcher_should_show(int force_show, int force_hide);

// Shows the pre-launch settings menu. Returns 1 when the user clicks Play (after persisting changed settings to
// dkb.ini via cfg_save), or 0 when the user clicks Quit / closes the window. When shot_spec is non-NULL
// ("path.png" or "path.png:tabIndex"), renders offscreen, saves a PNG screenshot via rt_write_png, and returns 0.
int launcher_run(const char *shot_spec);

#ifdef __cplusplus
}
#endif
