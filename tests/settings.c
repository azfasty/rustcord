#include "../plugins/settings.c"
#include <assert.h>

// Discord's sidebar: the icons of its pages, then its groups.
static struct { uint16_t icons[6]; char key[36]; uint64_t groups[3][8]; } data = {.icons = {7, 0x2e, 0x213, 0x24b, 0x12c, 8}, .key = "USER_SETTINGS_STAFF_ONLY_SECTION"};
static int no_icons;
static char dir[] = "/tmp/rustcord-test-XXXXXX", ran[8192];

int rustcord_find(const char *plugin, Function *list, int count) { (void)plugin, (void)list, (void)count; return 0; }
void rustcord_replace(Function *list, int count) { (void)list, (void)count; }
void rustcord_missing(const char *plugin, const char *name) { fprintf(stderr, "%s: %s\n", plugin, name); abort(); }
void *rustcord_called(const Function *function, size_t offset) { (void)function, (void)offset; return NULL; }
int rustcord_number(const Function *function, const char *code) { assert(function == &functions[DRAW_PAGE] && strchr(code, '|')); return 3; }
int rustcord_icon(const char *name) {
    for (int i = 0; i < ACTIONS; i++) if (!strcmp(actions[i].icon, name) && strcmp(name, "Refresh")) return 0x100 + i;
    static const struct { const char *name; int number; } icons[] = {{"Beaker", 0x2e}, {"Refresh", 0x213}, {"StaffBadge", 0x24b}, {"Fire", 0x12c}, {"Settings", 0x22a}, {"PuzzlePiece", 0x201}, {"UserCircle", 0x111}, {"UserCheck", 0x112}, {"Trash", 0x113}};
    for (int i = 0; i < 9; i++) if (!strcmp(icons[i].name, name)) return no_icons ? NO_ICON : icons[i].number;
    abort();
}
void *rustcord_search(const void *previous, const void *bytes, size_t len) {
    const char *from = previous ? (const char *)previous + 1 : (const char *)&data;
    return memmem(from, (const char *)(&data + 1) - from, bytes, len);
}
void rustcord_write(void *at, const void *bytes, size_t len) { memcpy(at, bytes, len); }
void rustcord_path(char path[4096], const char *name) { snprintf(path, 4096, "%s/rustcord/%s", dir, name); }
int rustcord_run(const char *command, const char *argument) { return snprintf(ran, sizeof ran, "%s|%s", command, argument), 0; }

static int refreshes, checks, restarts;
void rustcord_check_for_updates(void) { checks++; }
void rustcord_restart(void) { restarts++; }
static const char *update_state;
const char *rustcord_update_state(void) { return update_state; }
int rustcord_is_updated(void) { return !!update_state; }
int64_t rustcord_count_seconds(const char *id, int64_t since, void *window, void *app) { (void)id, (void)since, (void)window, (void)app; return 0; }
void rustcord_refresh_badges(void) { refreshes++; }
static const char *preset_state;
static Preset presets[2] = {{"Preset 1", "Azfa: avatar", "apply-1", "delete-1", 0xff6600}, {"Preset 2", "", "apply-2", "delete-2", -1}};
const char *rustcord_preset_state(void) { return preset_state; }
const Preset *rustcord_presets(size_t *count) { *count = 2; return presets; }
static char preset_asked[64];
void rustcord_save_preset(void *window, void *app) { (void)window, (void)app; strcpy(preset_asked, "save"); }
void rustcord_apply_preset(const char *name, void *window, void *app) { (void)window, (void)app; snprintf(preset_asked, sizeof preset_asked, "apply %s", name); }
void rustcord_delete_preset(const char *name) { snprintf(preset_asked, sizeof preset_asked, "delete %s", name); }
static const char *supporters[2];
char *rustcord_supporters(const char *group) { const char *names = supporters[!strcmp(group, "top supporters")]; return names ? strdup(names) : NULL; }

// A page is the titles and the names that were added to it.
static char drawn[1024];
static void fake_section(void *out, Section *section) { ((Element *)out)->words[0] = (uint64_t)section->title.at, ((Element *)out)->words[1] = (uint64_t)section->texts[0].at; assert(strlen(section->texts[0].at) == section->texts[0].len); }
static void fake_add(Section *section, Element *element) { (void)section; snprintf(drawn + strlen(drawn), sizeof drawn - strlen(drawn), "%s: %s\n", (char *)element->words[0], (char *)element->words[1]); }
static void expect_supporters(const char *top, const char *all, const char *expected) {
    supporters[1] = top, supporters[0] = all;
    Section page = new_section(NULL);
    *drawn = 0;
    add_supporters(&page, 1);
    add_supporters(&page, 0);
    assert(!strcmp(drawn, expected));
}

// The card, as what was put on it.
static uint64_t now[4];
static uint32_t colors[2];
static const uint64_t *fake_theme(void *app) { assert(app == now); return now; }
static void fake_box(Box *out, const void *place) { assert(place == &location); memset(out, 0, sizeof *out); }
static void fake_row(Box *out, const size_t *list) { assert(!list[0] && !list[2]); memset(out, 0, sizeof *out); }
static float fake_pixels(unsigned char size) { return size * 2; }
static void fake_padding(Box *out, Box *box, float size) { assert(out == box && size == 32); }
static void fake_corners(Box *out, Box *box, float size) { assert(out == box && size == 4); }
static void fake_border(Box *out, Box *box) { assert(out == box); }
static void fake_border_color(Box *out, Box *box, uint32_t color) { assert(out == box); colors[0] = color; }
static void fake_background(Box *out, Box *box, uint32_t color) { assert(out == box); colors[1] = color; }
static void fake_new_button(Button *out, const char *id, size_t len, const Text *label) { assert(strlen(id) == len); memset(out, 0, sizeof *out); out->element[0] = (uint64_t)label->at; }
static void fake_add_button(Box *out, Box *box, Button *button) {
    size_t value = ((const Click *)button->click)->value;
    int action = button->icon == 0x213 ? 0x100 + RESTART : button->icon == 0x100 + OPEN_FOLDER && value == OPEN_PRESETS ? 0x100 + OPEN_PRESETS : button->icon;
    assert(out == box && button->size == SMALL && (value + 0x100 == (size_t)action || value == (size_t)presets[0].name || value == (size_t)presets[1].name));
    snprintf(drawn + strlen(drawn), sizeof drawn - strlen(drawn), "[%s%s]", button->kind == BLUE ? "!" : "", (char *)button->element[0]);
}
static void fake_child(Box *out, Box *box, Element *element) { assert(out == box); snprintf(drawn + strlen(drawn), sizeof drawn - strlen(drawn), " %s", (char *)element->words[0]); }
static void fake_box_element(void *out, Box *box) { (void)box; ((Element *)out)->words[0] = ((Element *)out)->words[1] = (uint64_t)""; }
static void expect_card(int kind, size_t offset, const char *state, const char *expected) {
    static uint32_t theme_colors[0x300 / 4];
    now[2] = kind, now[3] = (uint64_t)theme_colors, update_state = state;
    theme_colors[(offset + 0x1b4) / 4] = 7, theme_colors[(offset + 0xc0) / 4] = 8;
    Section page = new_section(NULL), section = new_section("RustCord");
    *drawn = 0;
    section.texts[0] = text("");
    add_buttons(&section, 0, EDIT_CSS);
    add_card(&page, &section, -1, now);
    assert(colors[0] == 7 && colors[1] == 8 && !strcmp(drawn, expected));
    add_card(&page, &section, 0xff6600, now);
    assert(colors[0] == 0xff6600ff && colors[1] == 8);
    memset(theme_colors, 0, sizeof theme_colors);
}

static int redrawn;
static void fake_redraw(void *app, uint32_t index, uint32_t version) { assert(!app && index == 4 && version == 5); redrawn++; }
static void fake_redraw_once(void *app, uint32_t index, uint32_t version) { (void)app, (void)index, (void)version; }
static void *fake_title(void *out, int page) { (void)page; return out; }
static int fake_visible(int page, size_t flags) { (void)flags; return 0xffffff00 | (page == 2); }
static void *fake_draw(void *out, void *view, void *window, const uint64_t *context) { (void)view, (void)window, (void)context; return out; }
static int fake_is_drawn(void *host, int page, void *app) { assert(host && app); return 0xffffff00 | (page == 2); }
static int drawn_page, seen_page;
static void *fake_draw_page(void *out, int hash, char **view) {
    assert(hash == 9);
    drawn_page = (*view)[3], seen_page = open_page;
    return out;
}

int main(void) {
    char path[4096], old[4096];
    assert(mkdtemp(dir));
    functions[REDRAW].original = fake_redraw;
    functions[TITLE].original = fake_title;
    functions[IS_VISIBLE].original = fake_visible;
    functions[DRAW].original = fake_draw;
    functions[DRAW_PAGE].original = fake_draw_page;
    functions[IS_DRAWN_BY_VIEW].original = fake_is_drawn;

    // The choices of older versions are kept.
    snprintf(old, sizeof old, "%s/rustcord.conf", dir);
    FILE *file = fopen(old, "w");
    fputs("Unindent=1\nMessageLogger=0\nUnknown=1\nbroken\n", file);
    fclose(file);
    rustcord_load_settings();
    assert(access(old, F_OK) && rustcord_enabled[UNINDENT] && !rustcord_enabled[MESSAGE_LOGGER] && rustcord_enabled[BLOCK_ANALYTICS]);

    // Plugins that are not in the file are new, and stay so until they are shown or changed.
    char *news = rustcord_news();
    assert(news && strstr(news, "\nNoF1 {added}\n===") && strstr(news, "SilentTyping") && !strstr(news, "Unindent") && !strstr(news, "Custom CSS"));
    assert(strstr(strstr(news, "ClearURLs"), "off until") && !strstr(strstr(news, "PlatformViewer"), "off until"));
    free(news);
    functions[REDRAW].original = fake_redraw_once;
    on_switch((size_t[]){NO_F1}, 0, NULL, NULL);
    for (int i = 0; i < 2; i++) {
        news = rustcord_news();
        assert(news && !strstr(news, "NoF1") && strstr(news, "SilentTyping"));
        free(news);
        rustcord_load_settings();
    }
    rustcord_news_seen();
    assert(!rustcord_news());
    rustcord_load_settings();
    assert(!rustcord_news() && !rustcord_enabled[NO_F1] && rustcord_enabled[UNINDENT]);
    // Without a file, it is the first start: nothing is new.
    rustcord_path(path, "settings.conf");
    unlink(path);
    rustcord_load_settings();
    assert(!access(path, F_OK) && !rustcord_news());
    rustcord_load_settings();
    assert(!rustcord_news());
    functions[REDRAW].original = fake_redraw;

    // A switch turns its plugin off, then on, and the choice is kept.
    for (int n = 0; n < PLUGINS; n++) rustcord_enabled[n] = 1;
    view_id[0] = 4, view_id[1] = 5;
    size_t plugin = SILENT_TYPING;
    on_switch(&plugin, 0, NULL, NULL);
    assert(redrawn == 1 && !rustcord_enabled[SILENT_TYPING] && rustcord_enabled[MESSAGE_LOGGER]);
    rustcord_enabled[SILENT_TYPING] = 1;
    rustcord_load_settings();
    assert(!rustcord_enabled[SILENT_TYPING] && rustcord_enabled[MESSAGE_LOGGER]);
    on_switch(&plugin, 1, NULL, NULL);
    rustcord_load_settings();
    assert(rustcord_enabled[SILENT_TYPING]);

    // Editing the QuickCSS never replaces it.
    rustcord_path(path, "quick.css");
    on_button((size_t[]){EDIT_CSS}, NULL, NULL, NULL);
    assert(strstr(ran, "xdg-open") && strstr(ran, path) && !access(path, F_OK));
    file = fopen(path, "w");
    fputs("mine", file);
    fclose(file);
    on_button((size_t[]){EDIT_CSS}, NULL, NULL, NULL);
    char css[16] = "";
    file = fopen(path, "r");
    assert(fgets(css, sizeof css, file) && !strcmp(css, "mine"));
    fclose(file);

    on_button((size_t[]){REFRESH_BADGES}, NULL, NULL, NULL);
    assert(refreshes == 1);
    on_button((size_t[]){UPDATE}, NULL, NULL, NULL);
    assert(checks == 1 && redrawn == 3 && !restarts);
    on_button((size_t[]){SUPPORT}, NULL, NULL, NULL);
    assert(!strcmp(ran, "xdg-open \"$0\" &|https://discord.gg/RSkH6nmZUm"));
    on_button((size_t[]){RESTART}, NULL, NULL, NULL);
    assert(checks == 1 && restarts == 1);

    section_to_element = fake_section;
    functions[ADD_ELEMENT].original = fake_add;
    expect_supporters(NULL, NULL, "Supporters: Nobody yet.\n");
    for (int i = 0; i < 2; i++) expect_supporters("Al", "Bo, Cy", "Top Supporters: Al\nSupporters: Bo, Cy\n");
    expect_supporters("Al, Di", NULL, "Top Supporters: Al, Di\nSupporters: Nobody yet.\n");

    theme = fake_theme, new_box = fake_box, pixels = corner = fake_pixels, set_padding = fake_padding, set_corners = fake_corners, add_border = fake_border;
    set_border = fake_border_color, set_background = fake_background, add_button = fake_add_button, add_child = fake_child, box_to_element = fake_box_element;
    functions[STORY_ROW].original = fake_row;
    functions[NEW_BUTTON].original = fake_new_button;
    // The colors are after a header, in one of three places.
    const char *card = "[!Support RustCord][Check for Updates][View Source Code]: \n RustCord: \n";
    expect_card(0, 0, NULL, card);
    expect_card(1, 0x70, NULL, card);
    expect_card(2, 0x10, "Updated", "[!Support RustCord][Restart Discord][View Source Code]: \n RustCord: \n");
    Section others = new_section("Others");
    *drawn = 0, add_buttons(&others, EDIT_CSS, SAVE_PRESET);
    assert(!strcmp(drawn, "[Edit QuickCSS][Open Settings Folder][Refresh Badges][Restart Discord]: \n"));

    // The presets. Deleting needs two clicks on the same one.
    static const char *const expected[] = {
        "[!Save Current Profile][Open Presets Folder]: \nProfile Presets: A preset\n[!Apply][Delete]: \n Preset 1: \n[!Apply][Delete]: \n Preset 2: \n",
        "[!Save Current Profile][Open Presets Folder]: \nProfile Presets: A preset\n[!Apply][Delete]: \n Preset 1: \n[!Apply][Click Again to Delete]: \n Preset 2: \n"};
    functions[REDRAW].original = fake_redraw_once;
    for (int i = 0; i < 2; i++) {
        Section page = new_section(NULL);
        *drawn = 0, draw_presets(&page, now);
        char *words = strstr(drawn, " is your whole"), *end = words ? strchr(words, '\n') : NULL;
        assert(end), memmove(words, end, strlen(end) + 1);
        if (strcmp(drawn, expected[i])) fprintf(stderr, "expected %s\n     got %s\n", expected[i], drawn), abort();
        on_delete(&presets[1].name, NULL, NULL, now);
        assert(i ? !strcmp(preset_asked, "delete Preset 2") && !to_delete : !*preset_asked);
    }
    on_delete(&presets[0].name, NULL, NULL, now), asked_at -= 5, *preset_asked = 0;
    on_delete(&presets[0].name, NULL, NULL, now), on_delete(&presets[1].name, NULL, NULL, now);
    assert(!*preset_asked);
    on_apply(&presets[0].name, NULL, NULL, now);
    assert(!strcmp(preset_asked, "apply Preset 1"));
    on_button((size_t[]){SAVE_PRESET}, NULL, NULL, NULL);
    assert(!strcmp(preset_asked, "save"));
    char folder[4096];
    rustcord_path(folder, "presets");
    on_button((size_t[]){OPEN_PRESETS}, NULL, NULL, NULL);
    assert(strstr(ran, folder) && !rmdir(folder));

    // Only our three pages change.
    Text name = {0, NULL, 0};
    title(&name, 2);
    assert(!name.at && is_visible(2, 0) && !is_visible(3, 0) && !is_visible(0x18, 0) && is_visible(RUSTCORD_PAGE, 0) && is_visible(PLUGINS_PAGE, 0));
    title(&name, PLUGINS_PAGE);
    assert(!strcmp(name.at, "Plugins") && name.len == 7);
    title(&name, RUSTCORD_PAGE);
    assert(!strcmp(name.at, "RustCord") && name.len == 8);
    title(&name, PRESETS_PAGE);
    assert(!strcmp(name.at, "Profile Presets") && name.len == 15);
    rustcord_enabled[PROFILE_PRESETS] = 1, assert(is_visible(PRESETS_PAGE, 0));
    rustcord_enabled[PROFILE_PRESETS] = 0, assert(!is_visible(PRESETS_PAGE, 0));
    char view[8] = {0}, *at = view;
    page_offset = 3;
    const int pages[][3] = {{2, 2, 0}, {PLUGINS_PAGE, PLUGINS_PAGE, PLUGINS_PAGE}, {RUSTCORD_PAGE, PLUGINS_PAGE, RUSTCORD_PAGE}, {PRESETS_PAGE, PLUGINS_PAGE, PRESETS_PAGE}, {0x18, 0x18, 0}};
    for (int i = 0; i < 5; i++) {
        view[3] = pages[i][0];
        assert(draw_page(view, 9, &at) == view && drawn_page == pages[i][1] && seen_page == pages[i][2] && view[3] == pages[i][0] && !open_page);
    }
    assert(draw(view, NULL, NULL, NULL) == view); // Discord's own page.
    // Bytes, with anything above them.
    assert(is_drawn_by_view(view, 0x700 + RUSTCORD_PAGE, &at) && is_drawn_by_view(view, PLUGINS_PAGE, &at) && is_drawn_by_view(view, 2, &at) && !is_drawn_by_view(view, 3, &at));

    // The group of the sidebar, but not another use of its key.
    uint64_t group[] = {(uint64_t)data.key, 32, (uint64_t)"Staff Only", 10, 77, (uint64_t)view, 3};
    const uint64_t other[] = {(uint64_t)"OTHER", 5, (uint64_t)"Other", 5, 78, (uint64_t)(unsigned char[]){0x11, PLUGINS_PAGE}, 2};
    memcpy(data.groups[1], group, sizeof group);
    memcpy(data.groups[2], other, sizeof other);
    memcpy(data.groups[0], group, 16);
    data.groups[0][2] = (uint64_t)"Other text";
    no_icons = 1, add_section();
    assert(data.icons[2] == 0x213 && data.icons[3] == 0x24b && data.groups[1][1] == 8);
    memcpy(data.groups[1], group, sizeof group);
    no_icons = 0, add_section();
    assert(data.icons[0] == 7 && data.icons[1] == 0x111 && data.icons[2] == 0x22a && data.icons[3] == 0x24b && data.icons[4] == 0x201 && data.icons[5] == 8);
    const uint64_t *ours = data.groups[1];
    assert(data.groups[0][0] == (uint64_t)data.key && !strcmp((char *)ours[0], "RUSTCORD") && ours[1] == 8 && !strcmp((char *)ours[2], "RustCord") && ours[3] == 8 && !ours[4]);
    assert(ours[6] == 3 && !memcmp((void *)ours[5], (unsigned char[]){RUSTCORD_PAGE, PLUGINS_PAGE, PRESETS_PAGE}, 3));
    assert(data.groups[2][5] == other[5] && data.groups[2][6] == 1);

    unlink(path);
    rustcord_path(path, "settings.conf");
    unlink(path);
    rustcord_path(path, "");
    rmdir(path);
    rmdir(dir);
    puts("TEST_SETTINGS_OK");
}
