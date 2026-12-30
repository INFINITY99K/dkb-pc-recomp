// Non-Windows fallback stub for the pre-launch settings menu (runtime/launcher_win.c implements the native Win32 UI).
#include "launcher.h"

int launcher_should_show(int force_show, int force_hide) {
    (void)force_show;
    (void)force_hide;
    return 0;
}

int launcher_run(const char *shot_spec) {
    (void)shot_spec;
    return 1;
}
