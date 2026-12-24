// F1 no longer opens the help center. The ? button at the top still does.
#include <stdint.h>
#include "rustcord.h"

typedef struct { uint64_t *is_left; void *client; unsigned char *is_done; } Action; // A Rust closure that runs once.

static void open_help(Action *action, void *key, const void *key_functions, void *app);
#define CODE SYSTEM( \
    "41 57 41 56 53 48 83 ec 30 48 8b 07 48 83 38 00 48 c7 00 00 00 00 00 74 ?? 49 89 ce 48 89 fb 49 89 e7 4c 89 ff ff 52 18 " \
    "66 41 0f 6f 07 66 0f 74 05 ?? ?? ?? ?? 66 0f d7 c0 3d ff ff 00 00 75 ?? 48 8b 73 08 4c 8d 7c 24 08 4c 89 ff ff 15 ?? ?? " \
    "?? ?? 4d 89 77 f8 48 8d 35 ?? ?? ?? ?? ba 1b 00 00 00 4c 89 f7 ff 15 ?? ?? ?? ?? 48 8d 7c 24 10 ff 15 ?? ?? ?? ?? 48 8b " \
    "43 10 c6 00 01", \
    "55 56 57 53 48 83 ec ?? 48 8d 6c 24 50 48 c7 45 00 fe ff ff ff 48 8b 01 48 83 38 00 48 c7 00 00 00 00 00 74 ?? 4c 89 cf " \
    "48 89 ce 49 8b 40 18 48 8d 5d d0 48 89 d9 ff 15 ?? ?? ?? ?? 66 0f 6f 03 66 0f 74 05 ?? ?? ?? ?? 66 0f d7 c0 3d ff ff 00 " \
    "00 75 ?? 48 8b 56 08 48 8d 5d d8 48 89 d9 e8 ?? ?? ?? ?? 48 89 7b f8 48 8d 15 ?? ?? ?? ?? 41 b8 1b 00 00 00")
// Discord has it twice on Linux, for the two ways to call a closure.
enum { COPIES = SYSTEM(2, 1) };
static Function functions[] = {{"F1 opens the help center", CODE, open_help, 0, NULL}, {"F1 opens the help center, once", CODE, open_help, 0, NULL}};

static void open_help(Action *action, void *key, const void *key_functions, void *app) {
    if (rustcord_enabled[NO_F1]) { *action->is_left = 0, *action->is_done = 1; return; } // All that it does, except the link.
    ((void (*)(Action *, void *, const void *, void *))functions[0].original)(action, key, key_functions, app);
}

void rustcord_start_no_f1(void) { rustcord_hook("NoF1", functions, COPIES); }
