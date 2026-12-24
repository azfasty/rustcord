#include "../plugins/update.c"
#include <assert.h>

int rustcord_enabled[PLUGINS] = {[AUTOMATIC_UPDATES] = 1};
static int answer, clicked = 1, restarts, runs;
static char ran[4096], told[256];
int rustcord_run(const char *command, const char *argument) {
    int is_update = !!strstr(command, "exec sh");
    snprintf(is_update ? ran : told, is_update ? sizeof ran : sizeof told, "%s", is_update ? command : argument);
    if (is_update) assert(strstr(argument, "/update.sh")), runs++;
    return is_update ? answer : clicked;
}
void rustcord_notify(const char *text) { snprintf(told, sizeof told, "%s", text); }
void rustcord_restart(void) { restarts++; }

static const char *check_with(int status) {
    answer = status, *told = 0;
    check(NULL);
    assert(!strcmp(told, texts[state]) && rustcord_update_state());
    return told;
}

int main(void) {
    char path[4096];
    ssize_t len = readlink("/proc/self/exe", path, sizeof path - 16);
    assert(len > 0);
    path[len] = 0;
    strcpy(strrchr(path, '/') + 1, "update.sh");
    // It needs the script next to it.
    unlink(path);
    assert(update_now() == NOT_FROM_GITHUB && !runs);
    fclose(fopen(path, "w"));

    assert(!rustcord_update_state() && !rustcord_is_updated());
    assert(strstr(check_with(1), "up to date") && strstr(check_with(2), "did not answer") && strstr(check_with(3), "could not") && strstr(check_with(4), "not from GitHub"));
    assert(strstr(check_with(-1), "could not") && strstr(check_with(127), "could not") && runs == 6 && !rustcord_is_updated());
    // Discord only restarts when the notification or the button is clicked.
    assert(strstr(check_with(0), "Restart Discord") && !strcmp(rustcord_update_state(), "Updated") && rustcord_is_updated() && !restarts);
    rustcord_check_for_updates();
    assert(restarts == 1 && runs == 7);
    clicked = 0;
    check_with(0);
    assert(restarts == 2);
    state = CHECKING;
    rustcord_check_for_updates();
    assert(restarts == 2 && runs == 8);

    // At start, unless updates are off.
    answer = 1;
    rustcord_update_at_start(NULL);
    assert(at_start == UP_TO_DATE && strstr(ran, " start") && runs == 9);
    rustcord_enabled[AUTOMATIC_UPDATES] = 0;
    rustcord_update_at_start(NULL);
    assert(runs == 9);
    unlink(path);
}
