#include "../plugins/update.c"
#include <assert.h>

int rustcord_enabled[PLUGINS] = {[AUTOMATIC_UPDATES] = 1};
static int answer, clicked, restarts, runs, at_starts;
static char told[256];
int rustcord_update(int is_start) { runs++, at_starts += is_start; return answer; }
int rustcord_ask(const char *text, const char *button) { snprintf(told, sizeof told, "%s", text); assert(!strcmp(button, "Restart Discord")); return clicked; }
void rustcord_notify(const char *text) { snprintf(told, sizeof told, "%s", text); }
void rustcord_restart(void) { restarts++; }

static const char *check_with(int status) {
    answer = status, *told = 0;
    check(NULL);
    assert(!strcmp(told, texts[state]) && rustcord_update_state());
    return told;
}

int main(void) {
    assert(!rustcord_update_state() && !rustcord_is_updated());
    assert(strstr(check_with(1), "up to date") && strstr(check_with(2), "did not answer") && strstr(check_with(3), "could not") && strstr(check_with(4), "not from GitHub") && runs == 4 && !rustcord_is_updated());
    // Discord only restarts when the notification or the button is clicked.
    assert(strstr(check_with(0), "Restart Discord") && !strcmp(rustcord_update_state(), "Updated") && rustcord_is_updated() && !restarts);
    rustcord_check_for_updates();
    assert(restarts == 1 && runs == 5);
    clicked = 1;
    check_with(0);
    assert(restarts == 2);
    state = CHECKING;
    rustcord_check_for_updates();
    assert(restarts == 2 && runs == 6);

    // At start, unless updates are off.
    answer = 1;
    assert(!rustcord_update_at_start() && at_start == UP_TO_DATE && at_starts == 1 && runs == 7);
    answer = 0;
    assert(rustcord_update_at_start() && at_starts == 2);
    rustcord_enabled[AUTOMATIC_UPDATES] = 0;
    assert(!rustcord_update_at_start() && runs == 8);
}
