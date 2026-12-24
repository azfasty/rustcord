#include "../plugins/profile-presets.c"
#include <assert.h>
#include <sched.h>

static char folder[] = "/tmp/rustcord-test-XXXXXX";
void rustcord_path(char out[4096], const char *name) { snprintf(out, 4096, "%s/%s", folder, name); }
static char told[4096];
void rustcord_show(int is_error, const char *icon, const char *text) { snprintf(told + strlen(told), sizeof told - strlen(told), "%s%s|", is_error ? "!" : "", text); assert(is_error || *icon); }

static int has_account = 1;
static Client account = {folder, 77};
int rustcord_shown_client(void *window, void *app, Client *client) { assert(window && app); *client = account; return has_account; }

// Discord's servers: pictures, then requests, which wait here until the test answers.
static char downloaded[4096];
static int is_offline;
int rustcord_run(const char *command, const char *path) {
    const char *address = strstr(command, CDN) + strlen(CDN);
    snprintf(downloaded + strlen(downloaded), sizeof downloaded - strlen(downloaded), "%.*s|", (int)strcspn(address, "'"), address);
    if (is_offline) return 7;
    FILE *file = fopen(path, "w");
    fprintf(file, "%s picture of %s", strstr(address, ".gif") ? "GIF89a" : "\x89PNG", strstr(address, "avatars") ? "me" : "a banner");
    return fclose(file);
}
static AnswerHandler handler;
static char asked[8192];
static int cannot_send;
int rustcord_request(const Client *client, int method, const char *path, const char *json, AnswerHandler answer, void *data) {
    assert(client->at == folder && client->user == 77 && !data);
    if (cannot_send) return 0;
    assert(!handler);
    snprintf(asked, sizeof asked, "%d %s %s", method, path, json ? json : "");
    handler = answer;
    return 1;
}
static void reply(int status, const char *json, const char *message) {
    assert(handler);
    AnswerHandler now = handler;
    size_t len = strlen(json);
    char *exact = malloc(len + !len); // Not terminated: reading past the end is an error.
    handler = NULL;
    now(&(Answer){status, memcpy(exact, json, len), len, message, &(Client){folder, 77}}, NULL);
    free(exact);
}

static void same(char *got, const char *expected) {
    if (strcmp(got, expected)) fprintf(stderr, "expected %s\n     got %s\n", expected, got), abort();
    *got = 0;
}
static void sees_profile(const char *json) { same(asked, "1 /users/77/profile "); reply(200, json, ""); }
static void write_to(const char *path, const char *content) {
    char full[4096];
    rustcord_path(full, path);
    FILE *file = fopen(full, "w");
    assert(file && fputs(content, file) >= 0 && !fclose(file));
}
static void file_is(const char *path, const char *expected) {
    char full[4096];
    rustcord_path(full, path);
    char *text = read_file(full);
    if (!expected) assert(!text);
    else assert(text), same(text, expected);
    free(text);
}
static void put(const char *name) { // The time of files is only precise to a few milliseconds.
    usleep(20000);
    write_to(name, "RIFF1234WEBP");
}
static void save_as(const char *profile, const char *message) {
    rustcord_save_preset(folder, folder);
    assert(!strcmp(rustcord_preset_state(), "Saving"));
    rustcord_save_preset(folder, folder), rustcord_apply_preset("x", folder, folder), rustcord_delete_preset("Preset 1"); // One thing at a time.
    sees_profile(profile);
    while (rustcord_preset_state()) sched_yield();
    same(told, message);
}
static void apply(const char *name) { rustcord_apply_preset(name, folder, folder); }

#define USER(name, avatar, banner, more) "{\"user\": {\"id\": \"77\", \"global_name\": " name ", \"avatar\": " avatar ", \"banner\": " banner more "}, \"user_profile\": "
static const char full[] = USER("\"Azfa \\u00e9\"", "\"a_1f\"", "\"2e\"", ", \"accent_color\": 5, \"avatar_decoration_data\": {\"asset\": \"x\", \"sku_id\": \"11\"}, \"collectibles\": {\"nameplate\": {\"sku_id\": \"12\", \"label\": \"\"}}, "
    "\"display_name_styles\": {\"font_id\": 3, \"effect_id\": 4, \"colors\": [1, 2]}, \"primary_guild\": {\"identity_guild_id\": \"13\", \"identity_enabled\": true, \"tag\": \"T\"}")
    "{\"bio\": \"Hi \\\"you\\\"\\n\", \"pronouns\": \"he\", \"accent_color\": 5, \"theme_colors\": [255, 9], \"profile_effect\": {\"id\": \"14\", \"expires_at\": null}}}";
static const char empty[] = USER("null", "null", "null", ", \"avatar_decoration_data\": null, \"collectibles\": null") "{\"bio\": \"\", \"pronouns\": \"\", \"accent_color\": null, \"theme_colors\": null, \"profile_effect\": null}}";
#define FILE_OF(avatar, banner) "{\n  \"global_name\": \"Azfa \\u00e9\",\n  \"avatar\": " avatar ",\n  \"avatar_decoration_sku_id\": \"11\",\n  \"nameplate_sku_id\": \"12\",\n" \
    "  \"display_name_font_id\": 3,\n  \"display_name_effect_id\": 4,\n  \"display_name_colors\": [1, 2],\n  \"pronouns\": \"he\",\n  \"banner\": " banner ",\n  \"bio\": \"Hi \\\"you\\\"\\n\",\n" \
    "  \"accent_color\": 5,\n  \"theme_colors\": [255, 9],\n  \"profile_effect_id\": \"14\",\n  \"identity_enabled\": true,\n  \"identity_guild_id\": \"13\"\n}\n"

int main(void) {
    size_t count;
    assert(mkdtemp(folder));
    assert(rustcord_presets(&count) == NULL && !count && !rustcord_preset_state());

    // Saving.
    save_as(full, "Your profile is saved as Preset 1.|");
    same(downloaded, "/avatars/77/a_1f.gif?size=4096|/banners/77/2e.png?size=4096|");
    file_is("presets/Preset 1/profile.json", FILE_OF("\"a_1f\"", "\"2e\""));
    file_is("presets/Preset 1/avatar.gif", "GIF89a picture of me");
    save_as(empty, "Your profile is saved as Preset 2.|");
    same(downloaded, "");
    file_is("presets/Preset 2/avatar.png", NULL);
    is_offline = 1;
    save_as(full, "!The preset could not be saved.|");
    is_offline = 0, *downloaded = 0;
    save_as(USER("null", "\"../x'\"", "null", "") "{}}", "!The preset could not be saved.|"); // Not a code.
    same(downloaded, "");
    save_as("{\"message\": \"what\"}", "!The preset could not be saved.|");
    rustcord_save_preset(folder, folder), *asked = 0, reply(500, "", "");
    same(told, "!Discord refused this change (500).|!The preset could not be saved.|");
    has_account = 0;
    rustcord_save_preset(folder, folder), apply("Preset 1");
    same(told, "!The preset could not be saved.|!Preset 1 could not be applied.|");
    has_account = 1, cannot_send = 1;
    rustcord_save_preset(folder, folder), apply("Preset 1"), apply("Preset 9");
    same(told, "!The preset could not be saved.|!Preset 1 could not be applied.|!Preset 9 could not be applied.|");
    cannot_send = 0;

    // The list. It stays the same if nothing changes.
    const Preset *list = rustcord_presets(&count);
    assert(count == 2 && list == rustcord_presets(&count));
    assert(!strcmp(list[0].name, "Preset 1") && !strcmp(list[0].apply_id, "rustcord-apply-Preset 1") && !strcmp(list[0].delete_id, "rustcord-delete-Preset 1") && list[0].color == 255);
    assert(!strcmp(list[0].content, "Azfa \xc3\xa9: avatar, decoration, nameplate, name style, pronouns, banner, about me, banner color, colors, effect, server tag"));
    assert(!strcmp(list[1].name, "Preset 2") && !*list[1].content && list[1].color == -1);
    char path[4096];
    rustcord_path(path, "presets/Preset 10"), mkdir(path, 0700);
    assert(rustcord_presets(&count) == list && count == 2); // Without profile.json.
    write_to("presets/Preset 10/profile.json", "{\"avatar\": \"\", \"accent_color\": 16777215}");
    const Preset *longer = rustcord_presets(&count);
    assert(count == 3 && longer != list && longer[0].name == list[0].name && longer[1].name == list[1].name && !strcmp(longer[2].content, "avatar, banner color") && longer[2].color == 0xffffff);
    write_to("presets/Preset 10/profile.json", "{\"global_name\": \"\xc3\"}"); // Not UTF-8.
    assert(rustcord_presets(&count) && count == 2);
    write_to("presets/Preset 10/profile.json", "what");
    assert(rustcord_presets(&count) && count == 2);
    rustcord_path(path, "presets/Bad \xff"), mkdir(path, 0700);
    write_to("presets/Bad \xff/profile.json", "{}");
    assert(rustcord_presets(&count) && count == 2);

    // Applying to an empty profile.
    apply("Preset 1");
    assert(!strcmp(rustcord_preset_state(), "Applying Preset 1"));
    sees_profile(empty);
    same(asked, "8 /users/@me {\"global_name\":\"Azfa \\u00e9\",\"avatar\":\"data:image/gif;base64,R0lGODlhIHBpY3R1cmUgb2YgbWU=\",\"avatar_decoration_sku_id\":\"11\",\"nameplate_sku_id\":\"12\","
        "\"display_name_font_id\":3,\"display_name_effect_id\":4,\"display_name_colors\":[1, 2]}");
    reply(200, "{}", "");
    same(asked, "8 /users/@me/profile {\"pronouns\":\"he\",\"banner\":\"data:image/png;base64,iVBORyBwaWN0dXJlIG9mIGEgYmFubmVy\",\"bio\":\"Hi \\\"you\\\"\\n\",\"accent_color\":5,\"theme_colors\":[255, 9],\"profile_effect_id\":\"14\"}");
    reply(200, "{}", "");
    same(asked, "3 /users/@me/clan {\"identity_enabled\":true,\"identity_guild_id\":\"13\"}");
    reply(200, "{}", "");
    char *after = strdup(full);
    memcpy(strstr(after, "a_1f"), "a_99", 4), memcpy(strstr(after, "\"2e\""), "\"88\"", 4);
    sees_profile(after);
    same(told, "Preset 1 is now your profile.|");
    file_is("presets/Preset 1/profile.json", FILE_OF("\"a_99\"", "\"88\"")); // The new codes.
    apply("Preset 1"), sees_profile(after);
    same(told, "Preset 1 is already your profile.|");

    // Only what is different, and what goes with it.
    char *other = strdup(after);
    memcpy(strstr(other, "\"effect_id\": 4"), "\"effect_id\": 5", 14);
    apply("Preset 1"), sees_profile(other);
    same(asked, "8 /users/@me {\"display_name_font_id\":3,\"display_name_effect_id\":4,\"display_name_colors\":[1, 2]}");
    reply(200, "{}", ""), sees_profile(after);
    same(told, "Preset 1 is now your profile.|");

    // Removing everything.
    apply("Preset 2"), sees_profile(after);
    same(asked, "8 /users/@me {\"global_name\":null,\"avatar\":null,\"avatar_decoration_sku_id\":null,\"nameplate_sku_id\":null,\"display_name_font_id\":null,\"display_name_effect_id\":null,\"display_name_colors\":null}");
    reply(200, "{}", "");
    same(asked, "8 /users/@me/profile {\"pronouns\":\"\",\"banner\":null,\"bio\":\"\",\"accent_color\":null,\"theme_colors\":null,\"profile_effect_id\":null}");
    reply(200, "{}", "");
    same(asked, "3 /users/@me/clan {\"identity_enabled\":false,\"identity_guild_id\":null}");
    reply(204, "", "");
    sees_profile(empty);
    same(told, "Preset 2 is now your profile.|");

    // A refusal: the things go again one at a time.
    write_to("presets/Preset 2/profile.json", "{\"global_name\": \"New\", \"avatar\": \"77\", \"nameplate_sku_id\": \"5\", \"bio\": \"b\"}");
    put("presets/Preset 2/avatar.webp");
    apply("Preset 2"), sees_profile(empty);
    static const char picture[] = "\"data:image/webp;base64,UklGRjEyMzRXRUJQ\"";
    char expected[512];
    snprintf(expected, sizeof expected, "8 /users/@me {\"global_name\":\"New\",\"avatar\":%s,\"nameplate_sku_id\":\"5\"}", picture);
    same(asked, expected), reply(400, "", "Too fast.");
    same(told, "");
    same(asked, "8 /users/@me {\"global_name\":\"New\"}"), reply(200, "{}", "");
    snprintf(expected, sizeof expected, "8 /users/@me {\"avatar\":%s}", picture);
    same(asked, expected), reply(400, "", "Too fast.");
    same(told, "!Too fast.|");
    same(asked, "8 /users/@me {\"nameplate_sku_id\":\"5\"}"), reply(403, "", "");
    same(told, "!Discord refused this change (403).|");
    same(asked, "8 /users/@me/profile {\"bio\":\"b\"}"), reply(0, "", "");
    same(told, "!Discord did not answer.|");
    sees_profile(USER("\"New\"", "null", "null", "") "{\"bio\": \"\"}}");
    same(told, "!Discord did not change: avatar, nameplate, about me.|");
    file_is("presets/Preset 2/profile.json", "{\n  \"global_name\": \"New\",\n  \"avatar\": \"\",\n  \"nameplate_sku_id\": \"5\",\n  \"bio\": \"b\"\n}\n"); // The avatar is still to be sent.

    // Nothing more is asked once Discord says that it is too much.
    apply("Preset 2"), sees_profile(empty), *asked = 0, reply(429, "", "You are being rate limited."), sees_profile(empty);
    same(told, "!You are being rate limited.|!Discord did not change: name, avatar, nameplate, about me.|");

    // Edited by hand: the same text in another way, another picture, and what is not there does not change.
    write_to("presets/Preset 2/profile.json", "{ \"global_name\" : \"Azfa \xc3\xa9\", \"theme_colors\": [255,9], \"avatar\": \"a_99\" }");
    apply("Preset 2"), sees_profile(after);
    same(told, "Preset 2 is already your profile.|");
    put("presets/Preset 2/avatar.jpg");
    apply("Preset 2"), sees_profile(after);
    snprintf(expected, sizeof expected, "8 /users/@me {\"avatar\":%s}", picture);
    same(asked, expected), reply(200, "{}", "");
    memcpy(strstr(other, "a_99"), "a_55", 4);
    sees_profile(other);
    same(told, "Preset 2 is now your profile.|");
    apply("Preset 2"), sees_profile(other);
    same(told, "Preset 2 is already your profile.|");

    // Pictures that are not.
    usleep(20000), write_to("presets/Preset 2/avatar.png", "not a picture");
    apply("Preset 2"), sees_profile(other);
    same(told, "!The avatar of this preset cannot be read.|!Preset 2 could not be applied.|");
    write_to("presets/Preset 2/profile.json", "{\"global_name\": \"New\", \"avatar\": \"77\", \"banner\": \"1\", \"bio\": -1}");
    apply("Preset 2"), sees_profile(other);
    same(asked, "8 /users/@me {\"global_name\":\"New\"}"), reply(200, "{}", "");
    same(asked, "8 /users/@me/profile {\"bio\":-1}"), cannot_send = 1, reply(200, "{}", "");
    same(told, "!The avatar of this preset cannot be read.|!The banner of this preset cannot be read.|!Preset 2 could not be checked.|");
    cannot_send = 0;
    apply("Preset 2"), sees_profile(other), *asked = 0, reply(200, "{}", ""), *asked = 0, reply(200, "{}", ""), *asked = 0, reply(503, "", "");
    same(told, "!The avatar of this preset cannot be read.|!The banner of this preset cannot be read.|!Discord refused this change (503).|!Preset 2 could not be checked.|");

    // Deleting. What is not ours stays.
    write_to("presets/Preset 2/notes.txt", "mine");
    rustcord_delete_preset("Preset 1"), rustcord_delete_preset("Preset 2");
    rustcord_path(path, "presets/Preset 1"), assert(access(path, F_OK));
    file_is("presets/Preset 2/notes.txt", "mine"), file_is("presets/Preset 2/avatar.webp", NULL), file_is("presets/Preset 2/avatar.jpg", NULL);
    assert(rustcord_presets(&count) && !count);
    free(after), free(other);
    char command[64];
    snprintf(command, sizeof command, "rm -r %s", folder);
    assert(!system(command));
    puts("TEST_PROFILE_PRESETS_OK");
}
