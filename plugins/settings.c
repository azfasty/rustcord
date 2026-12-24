// The RustCord section of the settings, in place of pages that only Discord's staff can see.
// Choices are saved in ~/.config/rustcord/settings.conf.
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "rustcord.h"

static const struct { const char *id, *name, *description; } plugins[PLUGINS] = {
    [CUSTOM_CSS] = {"rustcord-custom-css", "Enable Custom CSS", "Apply the colors of your QuickCSS. Restart Discord to see a change."},
    [BLOCK_ANALYTICS] = {"rustcord-block-analytics", "Block Discord Analytics", "Block Discord's tracking analytics and crash reports. Restart Discord after a change."},
    [AUTOMATIC_UPDATES] = {"rustcord-automatic-updates", "Automatic Updates", "Looks for a new version of RustCord when Discord starts and every hour, and installs it."},
    [MESSAGE_LOGGER] = {"rustcord-message-logger", "MessageLogger", "Keeps deleted messages, in red, and the old versions of edited ones, in gray."},
    [SILENT_TYPING] = {"rustcord-silent-typing", "SilentTyping", "Nobody sees that you are typing."},
    [NO_REPLY_MENTION] = {"rustcord-no-reply-mention", "NoReplyMention", "Replies do not ping the person, unless you turn the ping on for that reply."},
    [CLEAR_URLS] = {"rustcord-clear-urls", "ClearURLs", "Removes trackers from the links you send."},
    [ANONYMISE_FILE_NAMES] = {"rustcord-anonymise-file-names", "AnonymiseFileNames", "Replaces the names of the files you send with random letters. Discord itself still sees the real name."},
    [UNINDENT] = {"rustcord-unindent", "Unindent", "Removes the extra indentation of the code blocks you send."},
    [SEND_TIMESTAMPS] = {"rustcord-send-timestamps", "SendTimestamps", "Turns a time in backticks, such as `14:30`, into one that everyone sees in their own time zone."},
    [PLATFORM_VIEWER] = {"rustcord-platform-viewer", "PlatformViewer", "Shows next to names if people are on a computer, a phone, a browser, a console or a VR headset."},
    [RELATIONSHIP_NOTIFIER] = {"rustcord-relationship-notifier", "RelationshipNotifier", "Tells you when a friend removes you, or when you are removed from a server or a group."},
    [CALL_TIMER] = {"rustcord-call-timer", "CallTimer", "Shows for how long you have been in a voice channel or a call."},
    [READ_ALL_NOTIFICATIONS] = {"rustcord-read-all-notifications", "ReadAllNotifications", "Adds a button at the top of Discord that marks all your servers as read."},
    [NO_F1] = {"rustcord-no-f1", "NoF1", "F1 no longer opens the help center in your browser."},
    [NEW_SESSIONS] = {"rustcord-new-sessions", "NewSessions", "Tells you when a new device logs in to your account, with its place."},
    [PROFILE_PRESETS] = {"rustcord-profile-presets", "ProfilePresets", "Saves your whole profile, with its pictures and colors, to put it back later in one click. It has its own page in the settings."},
};
int rustcord_enabled[PLUGINS] = {[CUSTOM_CSS] = 1, [BLOCK_ANALYTICS] = 1, [AUTOMATIC_UPDATES] = 1, [MESSAGE_LOGGER] = 1, [SILENT_TYPING] = 1, [PLATFORM_VIEWER] = 1, [RELATIONSHIP_NOTIFIER] = 1, [CALL_TIMER] = 1, [READ_ALL_NOTIFICATIONS] = 1, [NO_F1] = 1, [NEW_SESSIONS] = 1, [PROFILE_PRESETS] = 1};
static int is_new[PLUGINS]; // Added since the last start.

// The first three are on the card at the top of the page, the last two on the page of the presets.
enum { SUPPORT, UPDATE, VIEW_SOURCE, EDIT_CSS, OPEN_FOLDER, REFRESH_BADGES, RESTART, SAVE_PRESET, OPEN_PRESETS, ACTIONS };
static const struct { const char *id, *name, *icon; } actions[ACTIONS] = {
    [SUPPORT] = {"rustcord-support", "Support RustCord", "Heart"},
    [UPDATE] = {"rustcord-update", "Check for Updates", "Download"},
    [VIEW_SOURCE] = {"rustcord-view-source", "View Source Code", "AngleBrackets"},
    [EDIT_CSS] = {"rustcord-edit-css", "Edit QuickCSS", "PaintbrushThin"},
    [OPEN_FOLDER] = {"rustcord-open-folder", "Open Settings Folder", "Folder"},
    [REFRESH_BADGES] = {"rustcord-refresh-badges", "Refresh Badges", "Badge"},
    [RESTART] = {"rustcord-restart", "Restart Discord", "Refresh"},
    [SAVE_PRESET] = {"rustcord-save-preset", "Save Current Profile", "Bookmark"},
    [OPEN_PRESETS] = {"rustcord-open-presets", "Open Presets Folder", "Folder"},
};

static void *title(void *out, int page);
static int is_visible(unsigned char page, size_t flags);
static void *draw(void *out, void *view, void *window, const uint64_t *context);
static void *draw_page SYSTEM((void *out, int hash, char **view), (void *out, char *view, void *more, void *others, void *window, void *app));
static int is_drawn_by_view(void *host, int page, void *app);

enum { TITLE, IS_VISIBLE, DRAW, DRAW_PAGE, IS_DRAWN_BY_VIEW, NEW_SWITCH, NEW_BUTTON, STORY_CARD, STORY_ROW, STORY_BUTTON, STORY_BOX, SWITCH_ELEMENT, SECTION_USER, ADD_ELEMENT, OTHER_ADD_ELEMENT, REDRAW, FUNCTIONS };
// To a list, such as the start of a section. Discord has it twice.
#define ADD SYSTEM( \
        "41 57 41 56 53 48 89 f3 49 89 fe 4c 8b 3e 31 f6 4d 85 ff 40 0f 95 c6 ff 15 ?? ?? ?? ?? 49 8b 46 10 4d 85 ff " \
        "74 ?? 49 8b 4e 08 48 89 c2 48 c1 e2 05 4c 89 3c 11 0f 10 43 08 0f 11 44 11 08 48 8b 73 18 48 89 74 11 18 48 " \
        "ff c0 49 89 46 10 5b 41 5e 41 5f c3", \
        "55 56 48 83 ec ?? 48 8d 6c 24 30 48 c7 45 00 fe ff ff ff 48 89 ce 48 89 55 f8 48 8b 02 31 d2 48 89 45 f0 48 " \
        "85 c0 0f 95 c2 e8 ?? ?? ?? ?? 90 48 8b 46 10 4c 8b 45 f0 4d 85 c0 74 ?? 48 8b 4e 08 48 89 c2 48 c1 e2 05 4c " \
        "89 04 11 4c 8b 45 f8 41 0f 10 40 08 0f 11 44 11 08 4d 8b 40 18 4c 89 44 11 18 48 ff c0 48 89 46 10 48 83 c4 " \
        "38 5e 5d c3")
static Function functions[FUNCTIONS] = {
    [TITLE] = {"name of a page",
        SYSTEM("53 48 83 ec 20 48 89 fb 40 0f b6 c6 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 ff e0 48 8d 05 ?? ?? ?? ?? 49 "
        "89 e0 49 89 00 49 c7 40 08 08 00 00 00 49 c7 40 10 01 00 00 00 49 c7 40 18 00 00 00 00 48 8d 35 ?? ?? ?? ?? "
        "48 b9 be 2e df fa a9 40 c0 48 ba 16 00 00 00 e9 ?? ?? ?? ??",
        "56 48 83 ec ?? 48 89 ce 0f b6 c2 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 ff e0 48 8d 05 ?? ?? ?? ?? 48 8d "
        "4c 24 30 48 89 01 48 c7 41 08 08 00 00 00 48 c7 41 10 01 00 00 00 48 c7 41 18 00 00 00 00 48 89 4c 24 20 48 "
        "8d 15 ?? ?? ?? ?? 49 b9 be 2e df fa a9 40 c0 48 41 b8 16 00 00 00 e9 ?? ?? ?? ??"), title, 0, NULL},
    [IS_VISIBLE] = {"is a page in the sidebar",
        SYSTEM("48 b9 00 00 00 00 00 00 00 01 48 89 f0 48 c1 e8 28 83 e0 01 40 f6 c6 01",
        "49 b8 00 00 00 00 00 00 00 01 48 89 d0 48 c1 e8 28 83 e0 01 f6 c2 01 74 ?? 0f b6 c9 44 8d 49 f7 41 83 f9 0b"), is_visible, 17, NULL},
    [DRAW] = {"draw the staff page",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 c6 48 89 cb 48 89 d5 49 89 f5 48 89 7c 24 08 4c 8d "
        "bc 24 00 01 00 00",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff "
        "ff ff 4d 89 cc 4d 89 c7 49 89 d6 48 89 cb 4c 8d ad ?? ?? ?? ?? 4c 89 e9 e8 ?? ?? ?? ??"), draw, 0, NULL},
    [DRAW_PAGE] = {"draw the open page",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? ?? 89 ?? 48 89 7c 24 ?? 48 8b 05 ?? ?? ?? ?? 8b 40 20 85 "
        "c0 74 ?? c6 84 24 ?? ?? 00 00 ff eb ?? 89 f5",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff "
        "ff ff 4d 89 cd 4c 89 85 ?? ?? ?? ?? 48 89 d3 49 89 cc 4c 8b bd ?? ?? ?? ?? 48 8b 8d ?? ?? ?? ??"), draw_page, 0, NULL},
    // Newer versions keep most pages elsewhere, and ask this before they draw the open page as above.
    [IS_DRAWN_BY_VIEW] = {NULL,
        "41 57 41 56 53 49 89 d6 49 89 ff 89 f7 ff 15 ?? ?? ?? ?? 3c ff 74 ?? 89 c3 4c 89 ff ff 15 ?? ?? ?? ?? 48 89 "
        "c7 48 89 d6 4c 89 f2 ff 15 ?? ?? ?? ?? 0f b6 f0 83 e6 01 0f b6 d2 83 e2 01 0f b6 fb 5b 41 5e 41 5f ff 25 ?? "
        "?? ?? ?? 31 c0", is_drawn_by_view, 0, NULL},
    [NEW_SWITCH] = {"new switch",
        SYSTEM("55 41 56 53 48 81 ec ?? ?? ?? ?? 89 cd 48 89 fb c6 44 24 10 18 48 89 74 24 18 48 89 54 24 20",
        "55 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 44 88 cb 48 89 ce "
        "c6 85 ?? ?? ?? ?? 18 48 89 95 ?? ?? ?? ?? 4c 89 85 ?? ?? ?? ??"), NULL, 0, NULL},
    [NEW_BUTTON] = {"new button",
        SYSTEM("48 89 f8 48 8b 79 10 48 89 b8 f0 01 00 00 0f 10 01 0f 11 80 e0 01 00 00",
        "48 89 c8 49 8b 49 10 48 89 88 f0 01 00 00 41 0f 10 01 0f 11 80 e0 01 00 00 b1 02 88 88 ?? ?? ?? ?? c6 80 ?? "
        "?? ?? ?? 18 48 89 90 ?? ?? ?? ?? 4c 89 80 ?? ?? ?? ?? 66 ba ff ff 66 89 90 3a 03 00 00"), NULL, 0, NULL},
    [STORY_CARD] = {"card",
        SYSTEM("55 41 57 41 56 41 54 53 48 81 ec 10 08 00 00 49 89 cf 48 89 d3 49 89 fe 48 89 54 24 30 48 89 4c 24 38 4c 89 "
        "cf ff 15 ?? ?? ?? ?? 48 8b 48 10 48 8b 50 18 48 85 c9 74 ?? 83 f9 01 f0 48 ff 02 7e ?? 48 8b 70 20 48 83 fe "
        "ff 74 ?? 48 8b 78 28 48 85 f6 74 ?? 83 fe 02 f0 48 ff 07 7f ?? 0f 0b 4c 8b 40 30 48 8b 40 38 48 89 0c 24 48 "
        "89 54 24 08 48 89 74 24 10 48 89 7c 24 18 4c 89 44 24 20 48 89 44 24 28 48 8d 35 ?? ?? ?? ?? 48 8d 7c 24 40 "
        "ff 15 ?? ?? ?? ?? 48 8d 3d ?? ?? ?? ?? ff 15 ?? ?? ?? ?? f3 0f 59 05 ?? ?? ?? ?? 48 8d bc 24 b0 04 00 00 48 "
        "8d 74 24 40 ff 15 ?? ?? ?? ?? bf 10 00 00 00 ff 15 ?? ?? ?? ?? 48 8d 7c 24 40 48 8d b4 24 b0 04 00 00 ff 15 "
        "?? ?? ?? ?? 48 8d bc 24 b0 04 00 00 48 8d 74 24 40 ff 15 ?? ?? ?? ?? 48 8d 7c 24 40 48 8d b4 24 b0 04 00 00 "
        "ff 15 ?? ?? ?? ?? bf 0c 00 00 00 ff 15 ?? ?? ?? ?? 48 8d bc 24 b0 04 00 00 48 8d 74 24 40 ff 15 ?? ?? ?? ?? "
        "bf 02 00 00 00 ff 15 ?? ?? ?? ?? 48 8d 7c 24 40 48 8d b4 24 b0 04 00 00 ff 15 ?? ?? ?? ?? 48 8d bc 24 b0 04 "
        "00 00 48 8d 74 24 40 ff 15 ?? ?? ?? ?? 48 8b 0c 24 48 8b 44 24 08 48 85 c9 74 ?? 83 f9 02 75 ?? 48 83 c0 10 "
        "eb ?? 48 83 c0 70 8b 90 b4 01 00 00 48 8d 7c 24 40 48 8d b4 24 b0 04 00 00 ff 15 ?? ?? ?? ?? 48 8b 0c 24 48 "
        "8b 44 24 08 48 85 c9 74 ?? 83 f9 02 75 ?? 48 83 c0 10 eb ?? 48 83 c0 70 8b 90 c0 00 00 00 48 8d bc 24 b0 04 "
        "00 00 48 8d 74 24 40 ff 15 ?? ?? ?? ??",
        "55 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 4c 89 cf 48 "
        "89 ce 48 8b 8d ?? ?? ?? ?? 4c 89 85 ?? ?? ?? ?? 4c 89 85 ?? ?? ?? ?? 4c 89 8d ?? ?? ?? ??"), NULL, 0, NULL},
    [STORY_ROW] = {"row of buttons",
        SYSTEM("41 56 53 48 81 ec 18 01 00 00 48 89 f3 49 89 fe 48 8d 35 ?? ?? ?? ?? 48 8d 7c 24 08 ff 15 ?? ?? ?? ?? 48 8d "
        "bc 24 90 00 00 00 48 8d 74 24 08 ff 15 ?? ?? ?? ?? 48 8d 7c 24 08 48 8d b4 24 90 00 00 00 ff 15 ?? ?? ?? ?? "
        "bf 08 00 00 00 ff 15 ?? ?? ?? ?? 48 8d bc 24 90 00 00 00",
        "55 56 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 48 89 95 ?? ?? ?? ?? 48 "
        "89 ce c6 85 ?? ?? ?? ?? 01 48 8d 15 ?? ?? ?? ?? 48 8d 4d 28 e8 ?? ?? ?? ?? 90 c6 85 ?? ?? ?? ?? 01 48 8d 4d "
        "a0 48 8d 55 28 e8 ?? ?? ?? ?? 90 c6 85 ?? ?? ?? ?? 01 48 8d 4d 28 48 8d 55 a0 e8 ?? ?? ?? ?? 90 c6 85 ?? ?? "
        "?? ?? 01 b1 08 e8 ?? ?? ?? ?? 90"), NULL, 0, NULL},
    [STORY_BUTTON] = {"button in a box",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec 48 07 00 00 44 89 cd 4d 89 c6 49 89 cf 49 89 d4 49 89 f5 48 89 fb 48 "
        "8d 35 ?? ?? ?? ?? 48 89 e7 ff 15 ?? ?? ?? ?? 48 8d bc 24 88 00 00 00 4c 89 ee 4c 89 e2 4c 89 f9 4d 89 f0 ff "
        "15 ?? ?? ?? ?? 48 8d b4 24 88 00 00 00 c6 86 57 03 00 00 00 4c 8d b4 24 e8 03 00 00 ba 60 03 00 00 4c 89 f7 "
        "ff 15 ?? ?? ?? ?? 40 0f b6 d5 48 8d bc 24 88 00 00 00 4c 89 f6 ff 15 ?? ?? ?? ?? 4c 8d b4 24 e8 03 00 00 48 "
        "89 e6 48 8d 94 24 88 00 00 00 4c 89 f7 ff 15 ?? ?? ?? ?? 48 89 df 4c 89 f6 ff 15 ?? ?? ?? ??",
        "55 41 57 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 4c 89 "
        "cf 4c 89 c3 49 89 d6 48 89 ce 4c 8b bd ?? ?? ?? ?? 48 8d 15 ?? ?? ?? ?? 48 8d 8d ?? ?? ?? ?? e8 ?? ?? ?? ??"), NULL, 0, NULL},
    [STORY_BOX] = {"element in a box",
        SYSTEM("41 56 53 48 81 ec d8 05 00 00 49 89 f6 48 89 fb 48 8d 35 ?? ?? ?? ?? 48 8d bc 24 90 00 00 00 ff 15 ?? ?? ?? "
        "?? 48 8d bc 24 30 03 00 00 48 8d b4 24 90 00 00 00 ff 15 ?? ?? ?? ?? 48 8d bc 24 90 00 00 00 48 8d b4 24 30 "
        "03 00 00 ff 15 ?? ?? ?? ?? 41 0f 10 06 41 0f 10 4e 10 48 8d 94 24 30 03 00 00 0f 29 4a 10 0f 29 02 48 8d 7c "
        "24 08 48 8d b4 24 90 00 00 00 ff 15 ?? ?? ?? ??",
        "55 56 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 48 89 95 ?? ?? ?? ?? 48 "
        "89 ce c6 85 ?? ?? ?? ?? 01 48 8d 15 ?? ?? ?? ?? 48 8d 8d ?? ?? ?? ?? e8 ?? ?? ?? ?? 90 c6 85 ?? ?? ?? ?? 01 "
        "48 8d 4d a0 48 8d 95 ?? ?? ?? ?? e8 ?? ?? ?? ?? 90 c6 85 ?? ?? ?? ?? 01 48 8d 8d ?? ?? ?? ?? 48 8d 55 a0 e8 "
        "?? ?? ?? ?? 90 48 8b 85 ?? ?? ?? ?? 0f 10 00 0f 10 48 10"), NULL, 0, NULL},
    [SWITCH_ELEMENT] = {"switch to element",
        SYSTEM("53 48 81 ec ?? ?? ?? ?? 48 89 fb 48 8d 7c 24 10 ba 60 02 00 00 ff 15 ?? ?? ?? ?? c7 84 24 ?? 05 00 00 00 00 "
        "00 00 48 c7 84 24 70 02 00 00 02 00 00 00 0f 57 c0 0f 11 84 24 ?? 05 00 00 48 c7 04 24 00 00 00 00 c6 84 24 "
        "?? 05 00 00 00 48 c7 84 24 f0 04 00 00 02 00 00 00 48 8d 05 ?? ?? ?? ?? 48 89 84 24 ?? 05 00 00 48 c7 84 24 "
        "?? 05 00 00 17 00 00 00 48 89 e6 48 89 df ff 15",
        "56 48 81 ec ?? ?? ?? ?? 48 89 ce 48 8d 4c 24 30 41 b8 60 02 00 00 e8 ?? ?? ?? ?? c7 84 24 ?? ?? ?? ?? 00 00 "
        "00 00 48 c7 84 24 ?? ?? ?? ?? 02 00 00 00 0f 57 c0 0f 11 84 24 ?? ?? ?? ?? 48 c7 44 24 20 00 00 00 00 c6 84 "
        "24 ?? ?? ?? ?? 00 48 c7 84 24 ?? ?? ?? ?? 02 00 00 00 48 8d 05 ?? ?? ?? ?? 48 89 84 24 ?? ?? ?? ?? 48 c7 84 "
        "24 ?? ?? ?? ?? 17 00 00 00"), NULL, 0, NULL},
    [SECTION_USER] = {"section to element",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 89 fb 4c 8d b4 24 d8 00 00 00 ba 90 00 00 00 4c 89 f7 "
        "ff 15 ?? ?? ?? ?? 31 f6 49 83 3e ff 40 0f 95 c6 48 89 df ff 15 ?? ?? ?? ?? 48 89 c7 48 89 d6 ff 15 ?? ?? ?? "
        "?? 4c 8d 73 40 48 8b 43 40 48 8d 4b 08 48 83 f8 03 4c 8b 23 4c 0f 42 e3 4c 0f 43 f1 41 bd 02 00 00 00 4c 0f "
        "43 e8 4d 8b 3e 4d 39 fd 0f 86 ?? ?? ?? ?? 4c 89 f8 48 c1 e0 05 49 01 c4 48 8b ac 24 d8 00 00 00 48 c7 84 24 "
        "d8 00 00 00 ff ff ff ff 48 83 fd ff 0f 84 ?? ?? ?? ?? ba 88 00 00 00 48 8d 7c 24 48 48 8d b4 24 e0 00 00 00 "
        "ff 15 ?? ?? ?? ?? 48 89 6c 24 40 48 8d 7c 24 20 48 8d 74 24 40 48 8d 15 ?? ?? ?? ?? ff 15 ?? ?? ?? ??",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff "
        "ff ff 48 89 ce 48 8d 7d 30 41 b8 90 00 00 00 48 89 f9 e8 ?? ?? ?? ?? 31 d2 48 83 3f ff 0f 95 c2 c6 85 ?? ?? "
        "?? ?? 00"), NULL, 0, NULL},
    [ADD_ELEMENT] = {"add an element", ADD, NULL, 0, NULL},
    [OTHER_ADD_ELEMENT] = {"add an element", ADD, NULL, 0, NULL},
    [REDRAW] = {"redraw a view",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 89 d1 89 f2 49 89 fe 89 34 24 89 4c 24 04|"
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 89 d5 41 89 f7 49 89 fd 89 34 24 89 54 24 04",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 45 70 fe ff ff ff 45 "
        "89 c6 41 89 d7 48 89 cf 89 55 60"), NULL, 0, NULL},
};
// Discord's numbers for its pages. Ours take the place of three, and are drawn by the code of the last.
enum { PRESETS_PAGE = 0x16, RUSTCORD_PAGE, PLUGINS_PAGE = 0x19 };
enum { SMALL = 1, BLUE = 0, GRAY }; // The size and the kinds of buttons.

// Rust values, as Phoenix lays them out.
typedef struct { uint64_t tag; const char *at; size_t len; } Text; // A static SharedString.
typedef struct { size_t strong, weak, value; } Click; // An Rc<dyn Fn>.
typedef struct { uint64_t unknown[0x98 / 8]; Text label, description; uint64_t rest[0x180 / 8]; const void *click, *click_functions; uint64_t checked; } Switch;
typedef struct { uint64_t element[0x2e8 / 8]; const void *click, *click_functions; uint64_t rest[0x40 / 8]; uint16_t unknown, icon; char more[0x14]; unsigned char size, others[6], kind; uint64_t last; } Button;
typedef struct { uint64_t words[4]; } Element;
typedef struct { uint64_t words[0x88 / 8]; } Box; // A div.
typedef struct { size_t capacity; const void *children; size_t len; Text title, texts[2]; const void *location; uint64_t unknown[4], style; } Section;
_Static_assert(sizeof(Switch) == 0x260 && offsetof(Switch, click) == 0x248 && offsetof(Button, icon) == 0x33a && offsetof(Button, kind) == 0x357 && sizeof(Button) == 0x360 && sizeof(Section) == 0x90, "Phoenix's sizes");

static uint32_t view_id[2];
static int open_page, page_offset;
static void (*make_element)(void *out, Section *section, const void *location);
// What Discord makes boxes with. Each one changes a box, and writes it to its first argument.
static void (*new_box)(Box *out, const void *location), (*add_border)(Box *out, Box *box);
static void (*set_padding)(Box *out, Box *box, float size), (*set_corners)(Box *out, Box *box, float size);
static void (*set_border)(Box *out, Box *box, uint32_t color), (*set_background)(Box *out, Box *box, uint32_t color);
static void (*add_button)(Box *out, Box *box, Button *button), (*add_child)(Box *out, Box *box, Element *element), (*box_to_element)(void *out, Box *box);
static float (*pixels)(unsigned char size), (*corner)(unsigned char size); // With the zoom of the window.
static const uint64_t *(*theme)(void *app);

static void save(void) {
    char path[4096];
    rustcord_path(path, "settings.conf");
    FILE *file = fopen(path, "w");
    if (!file) { perror("RustCord: settings not saved"); return; }
    for (int n = 0; n < PLUGINS; n++) if (!is_new[n]) fprintf(file, "%s=%d\n", plugins[n].name, rustcord_enabled[n]);
    if (fclose(file)) perror("RustCord: settings not saved");
}

void rustcord_load_settings(void) {
    char path[4096], old[4096], line[64];
    rustcord_path(path, "");
    mkdir(path, 0700);
    rustcord_path(path, "settings.conf");
    rustcord_path(old, "../rustcord.conf");
    if (access(path, F_OK)) rename(old, path); // Where it was before.
    FILE *file = fopen(path, "r");
    if (!file) { save(); return; } // Every plugin is new, so none is.
    for (int n = MESSAGE_LOGGER; n < PLUGINS; n++) is_new[n] = 1;
    while (fgets(line, sizeof line, file)) {
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = 0;
        for (int n = 0; n < PLUGINS; n++) if (!strcmp(line, plugins[n].name)) rustcord_enabled[n] = *value == '1', is_new[n] = 0;
    }
    fclose(file);
}

char *rustcord_news(void) {
    char *text = NULL;
    size_t len;
    FILE *out = memchr(is_new, 1, sizeof is_new) ? open_memstream(&text, &len) : NULL;
    if (!out) return NULL;
    fputs("RustCord was updated and has new plugins. You can turn them on and off in **Settings > RustCord > Plugins**.\n", out);
    for (int n = 0; n < PLUGINS; n++)
        if (is_new[n]) fprintf(out, "\n%s {added}\n======================\n\n%s%s\n", plugins[n].name, plugins[n].description, rustcord_enabled[n] ? "" : " It is off until you turn it on.");
    return fclose(out) ? NULL : text;
}

void rustcord_news_seen(void) {
    memset(is_new, 0, sizeof is_new);
    save();
}

static void redraw(void *app) { ((void (*)(void *, uint32_t, uint32_t))functions[REDRAW].original)(app, view_id[0], view_id[1]); }

static void on_switch(const size_t *plugin, int checked, void *window, void *app) {
    (void)checked, (void)window;
    rustcord_enabled[*plugin] = !rustcord_enabled[*plugin], is_new[*plugin] = 0;
    save();
    redraw(app);
}

static void edit_css(void) {
    char path[4096];
    rustcord_path(path, "quick.css");
    FILE *file = fopen(path, "ax"); // Not if it exists.
    if (file) {
        fputs("/* Remove the slashes and stars around a line to try it, then restart Discord.\n"
              "   Only variables that set a color work: Discord is not a web page anymore. */\n:root {\n"
              "    /* --background-base-lowest: #11111b; */\n    /* --background-base-lower: #181825; */\n"
              "    /* --background-base-low: #1e1e2e; */\n    /* --background-surface-high: #313244; */\n"
              "    /* --text-default: #cdd6f4; */\n}\n", file);
        fclose(file);
    }
    rustcord_open(path);
}

static void on_button(const size_t *action, const void *event, void *window, void *app) {
    char path[4096];
    (void)event;
    if (*action == UPDATE) rustcord_check_for_updates(), redraw(app);
    if (*action == SAVE_PRESET) rustcord_save_preset(window, app), redraw(app);
    if (*action == OPEN_PRESETS) rustcord_path(path, "presets"), mkdir(path, 0700), rustcord_open(path);
    if (*action == EDIT_CSS) edit_css();
    if (*action == OPEN_FOLDER) rustcord_path(path, ""), rustcord_open(path);
    if (*action == REFRESH_BADGES) rustcord_refresh_badges();
    if (*action == SUPPORT) rustcord_open("https://discord.gg/RSkH6nmZUm");
    if (*action == VIEW_SOURCE) rustcord_open("https://github.com/azfasty/rustcord");
    if (*action == RESTART) rustcord_restart();
}

// The first click on Delete asks for a second one.
static const char *to_delete;
static time_t asked_at;
static int is_to_delete(const char *name) { return name == to_delete && time(NULL) - asked_at < 5; }

static void on_apply(const char *const *name, const void *event, void *window, void *app) {
    (void)event;
    rustcord_apply_preset(*name, window, app);
    redraw(app);
}

static void on_delete(const char *const *name, const void *event, void *window, void *app) {
    (void)event, (void)window;
    if (is_to_delete(*name)) rustcord_delete_preset(*name), to_delete = NULL;
    else to_delete = *name, asked_at = time(NULL);
    redraw(app);
}

static int is_ours(int page) { return page == RUSTCORD_PAGE || page == PLUGINS_PAGE || page == PRESETS_PAGE; }

static void *title(void *out, int page) {
    page &= 0xff;
    if (!is_ours(page)) return ((void *(*)(void *, int))functions[TITLE].original)(out, page);
    *(Text *)out = page == RUSTCORD_PAGE ? (Text){0x18, "RustCord", 8} : page == PLUGINS_PAGE ? (Text){0x18, "Plugins", 7} : (Text){0x18, "Profile Presets", 15};
    return out;
}

static int is_visible(unsigned char page, size_t flags) {
    if (page == PRESETS_PAGE) return rustcord_enabled[PROFILE_PRESETS];
    return is_ours(page) || (((int (*)(int, size_t))functions[IS_VISIBLE].original)(page, flags) & 1);
}

static Text text(const char *string) { return (Text){0x18, string, strlen(string)}; }

static const struct { const char *file; size_t len; uint32_t line, column; } location = {"rustcord", 8, 1, 1}; // Discord wants one.

static Section new_section(const char *name) {
    const Text none = {0xff, NULL, 0};
    return (Section){0, (void *)8, 0, name ? text(name) : none, {none, none}, &location, {0}, 3};
}

static void section_to_element(void *out, Section *section) { make_element(out, section, &location); }

static void add_element(Section *section, Element *element) { ((void (*)(Section *, Element *))functions[ADD_ELEMENT].original)(section, element); }

static void add_switches(Section *section, size_t first, size_t end) {
    static const struct { void *drop; size_t size, align; void (*call[3])(const size_t *, int, void *, void *); } click_functions = {NULL, 8, 8, {on_switch, on_switch, on_switch}};
    static Click clicks[PLUGINS];
    for (size_t n = first; n < end; n++) {
        Switch full;
        Element element;
        ((void (*)(void *, const char *, size_t, int))functions[NEW_SWITCH].original)(&full, plugins[n].id, strlen(plugins[n].id), rustcord_enabled[n]);
        full.label = text(plugins[n].name);
        full.description = text(plugins[n].description);
        clicks[n] = (Click){1 << 30, 1 << 30, n}; // Never freed by Phoenix.
        full.click = &clicks[n];
        full.click_functions = &click_functions;
        ((void (*)(Element *, Switch *))functions[SWITCH_ELEMENT].original)(&element, &full);
        add_element(section, &element);
    }
}

typedef struct { void *drop; size_t size, align; void (*call[3])(const size_t *, const void *, void *, void *); } ClickFunctions;

static void new_row(Box *out) { ((void (*)(Box *, const size_t *))functions[STORY_ROW].original)(out, (size_t[]){0, 8, 0}); } // An empty Vec.

// Side by side, and below when there is no more room. The click stays in memory.
static void add_to_row(Box *row, const char *id, const char *name, const char *icon, int kind, Click *click, size_t value, const ClickFunctions *click_functions) {
    Button button;
    Text label = text(name);
    ((void (*)(void *, const char *, size_t, Text *))functions[NEW_BUTTON].original)(&button, id, strlen(id), &label);
    button.icon = rustcord_icon(icon);
    button.size = SMALL;
    button.kind = kind;
    *click = (Click){1 << 30, 1 << 30, value};
    button.click = click;
    button.click_functions = click_functions;
    add_button(row, row, &button);
}

static void add_buttons(Section *section, size_t first, size_t end) {
    static const ClickFunctions click_functions = {NULL, 8, 8, {on_button, on_button, on_button}};
    static Click clicks[ACTIONS];
    Box row;
    Element element;
    new_row(&row);
    for (size_t n = first; n < end; n++)
        add_to_row(&row, actions[n].id, actions[n == UPDATE && rustcord_is_updated() ? RESTART : n].name, actions[n].icon, n == SUPPORT || n == SAVE_PRESET ? BLUE : GRAY, &clicks[n], n, &click_functions);
    box_to_element(&element, &row);
    add_element(section, &element);
}

// Puts a section on something that looks like the cards of Discord's settings. The border can have a color, or -1.
static void add_card(Section *page, Section *section, int color, void *app) {
    const uint64_t *now = theme(app);
    const char *colors = (const char *)now[3] + (now[2] == 0 ? 0 : now[2] == 2 ? 0x10 : 0x70);
    Box card;
    Element element;
    new_box(&card, &location);
    set_padding(&card, &card, pixels(16));
    set_corners(&card, &card, corner(2));
    add_border(&card, &card);
    set_border(&card, &card, color < 0 ? *(const uint32_t *)(colors + 0x1b4) : (uint32_t)color << 8 | 0xff);
    set_background(&card, &card, *(const uint32_t *)(colors + 0xc0));
    section_to_element(&element, section);
    add_child(&card, &card, &element);
    box_to_element(&element, &card);
    add_element(page, &element);
}

static void add_preset(Section *page, const Preset *preset, Click clicks[2], void *app) {
    static const ClickFunctions apply_functions = {NULL, 8, 8, {(void *)on_apply, (void *)on_apply, (void *)on_apply}}, delete_functions = {NULL, 8, 8, {(void *)on_delete, (void *)on_delete, (void *)on_delete}};
    Section section = new_section(preset->name);
    Box row;
    Element element;
    section.texts[0] = text(preset->content);
    new_row(&row);
    add_to_row(&row, preset->apply_id, "Apply", "UserCheck", BLUE, &clicks[0], (size_t)preset->name, &apply_functions);
    add_to_row(&row, preset->delete_id, is_to_delete(preset->name) ? "Click Again to Delete" : "Delete", "Trash", GRAY, &clicks[1], (size_t)preset->name, &delete_functions);
    box_to_element(&element, &row);
    add_element(&section, &element);
    add_card(page, &section, preset->color, app);
}

static void draw_presets(Section *page, void *app) {
    static Click clicks[64][2];
    const char *state = rustcord_preset_state();
    size_t count;
    const Preset *presets = rustcord_presets(&count);
    Section start = new_section("Profile Presets");
    Element element;
    start.texts[0] = text("A preset is your whole profile: name, pronouns, about me, avatar, banner, colors, decoration, nameplate, effect and server tag. To rename one, rename its folder.");
    if (state) start.texts[1] = text(state);
    add_buttons(&start, SAVE_PRESET, ACTIONS);
    section_to_element(&element, &start);
    add_element(page, &element);
    for (size_t n = 0; n < count && n < sizeof clicks / sizeof *clicks; n++) add_preset(page, &presets[n], clicks[n], app);
}

// The names are the description of a section that has nothing else.
static void add_supporters(Section *page, int top) {
    static char *shown[2];
    char *names = rustcord_supporters(top ? "top supporters" : "supporters");
    if (!names && top) return;
    if (names && shown[top] && !strcmp(names, shown[top])) free(names);
    else shown[top] = names; // The old names are not freed, because Discord may still show them.
    Section section = new_section(top ? "Top Supporters" : "Supporters");
    section.texts[0] = text(shown[top] ? shown[top] : "Nobody yet.");
    Element element;
    section_to_element(&element, &section);
    add_element(page, &element);
}

static void *draw(void *out, void *view, void *window, const uint64_t *context) {
    if (!open_page) return ((void *(*)(void *, void *, void *, const uint64_t *))functions[DRAW].original)(out, view, window, context);
    memcpy(view_id, context + 1, sizeof view_id);
    if (open_page == PLUGINS_PAGE) {
        Section section = new_section("Plugins");
        add_switches(&section, MESSAGE_LOGGER, PLUGINS);
        section_to_element(out, &section);
        return out;
    }
    rustcord_count_seconds("rustcord-page", 0, window, (void *)context[0]); // To show what happens, such as the end of the check for updates.
    Section page = new_section(NULL), card = new_section("RustCord"), buttons = new_section("Quick Actions"), switches = new_section("Settings");
    Element element;
    if (open_page == PRESETS_PAGE) {
        draw_presets(&page, (void *)context[0]);
        section_to_element(out, &page);
        return out;
    }
    const char *state = rustcord_update_state();
    card.texts[0] = text("RustCord is free, and every plugin is for everyone. If you want to help, open a ticket on the RustCord server: gifts of 7 € or more get a custom badge, for life.");
    if (state) card.texts[1] = text(state); // A badge after the name.
    add_buttons(&card, 0, EDIT_CSS);
    add_card(&page, &card, -1, (void *)context[0]);
    add_buttons(&buttons, EDIT_CSS, SAVE_PRESET);
    section_to_element(&element, &buttons);
    add_element(&page, &element);
    add_switches(&switches, 0, MESSAGE_LOGGER);
    section_to_element(&element, &switches);
    add_element(&page, &element);
    add_supporters(&page, 1);
    add_supporters(&page, 0);
    section_to_element(out, &page);
    return out;
}

// Discord has nothing to draw for our first page, so the second is open for the time of the call.
static void *draw_page SYSTEM((void *out, int hash, char **view), (void *out, char *view, void *more, void *others, void *window, void *app)) {
    unsigned char *page = (unsigned char *)SYSTEM(*view, view) + page_offset, saved = *page;
    if (is_ours(saved)) open_page = saved, *page = PLUGINS_PAGE;
    void *result = ((void *(*) SYSTEM((void *, int, char **), (void *, char *, void *, void *, void *, void *)))functions[DRAW_PAGE].original) SYSTEM((out, hash, view), (out, view, more, others, window, app));
    *page = saved;
    open_page = 0;
    return result;
}

static int is_drawn_by_view(void *host, int page, void *app) {
    return is_ours(page & 0xff) || (((int (*)(void *, int, void *))functions[IS_DRAWN_BY_VIEW].original)(host, page, app) & 1);
}

// Renames the group of the sidebar that holds our pages and gives them icons.
static void add_section(void) {
    static const unsigned char pages[] = {RUSTCORD_PAGE, PLUGINS_PAGE, PRESETS_PAGE};
    static const char key[] = "USER_SETTINGS_STAFF_ONLY_SECTION";
    const uint16_t staff_icons[] = {rustcord_icon("Beaker"), rustcord_icon("Refresh"), rustcord_icon("StaffBadge"), rustcord_icon("Fire")};
    const uint16_t icons[] = {rustcord_icon("UserCircle"), rustcord_icon("Settings"), staff_icons[2], rustcord_icon("PuzzlePiece")};
    char *table = rustcord_search(NULL, staff_icons, sizeof staff_icons);
    if (table && staff_icons[0] != NO_ICON && icons[0] != NO_ICON && icons[1] != NO_ICON && icons[3] != NO_ICON) rustcord_write(table, icons, sizeof icons);
    for (char *name = NULL; (name = rustcord_search(name, key, sizeof key - 1));) {
        uint64_t start[] = {(uint64_t)name, sizeof key - 1};
        for (uint64_t *group = NULL; (group = rustcord_search(group, start, sizeof start));) {
            if (group[3] != 10 || group[6] != 3 || memcmp((char *)group[2], "Staff Only", 10)) continue;
            // The key and the hash of its translation, which does not exist, the name and the pages.
            uint64_t ours[] = {(uint64_t)"RUSTCORD", 8, (uint64_t)"RustCord", 8, 0, (uint64_t)pages, sizeof pages};
            rustcord_write(group, ours, sizeof ours);
            // The next group, "Other", has the page that became ours at its end.
            const uint64_t *other = group + 8;
            if (other[3] == 5 && other[6] == 2 && ((unsigned char *)other[5])[1] == PLUGINS_PAGE) rustcord_write(group + 14, &(uint64_t){1}, 8);
            return;
        }
    }
    rustcord_missing("Settings", "sections");
}

void rustcord_start_settings(void) {
    if (rustcord_find("Settings", functions, FUNCTIONS)) return;
    const struct { void *to; int function; size_t offset; } calls[] = {
        {&theme, STORY_CARD, SYSTEM(0x25, 0x49)}, {&new_box, STORY_CARD, SYSTEM(0x90, 0xcb)}, {&pixels, STORY_CARD, SYSTEM(0xc3, 0x111)}, {&set_padding, STORY_CARD, SYSTEM(0xd6, 0x12c)},
        {&corner, STORY_CARD, SYSTEM(0x125, 0x195)}, {&set_corners, STORY_CARD, SYSTEM(0x138, 0x1b0)}, {&add_border, STORY_CARD, SYSTEM(0x14b, 0x1c8)}, {&set_border, STORY_CARD, SYSTEM(0x181, 0x209)},
        {&set_background, STORY_CARD, SYSTEM(0x1b7, 0x24a)}, {&add_button, STORY_BUTTON, SYSTEM(0x9d, 0xc3)}, {&box_to_element, STORY_BUTTON, SYSTEM(0xa9, 0xd0)}, {&add_child, STORY_BOX, SYSTEM(0x76, 0xa1)}};
    for (size_t i = 0; i < sizeof calls / sizeof *calls; i++) {
        void *found = rustcord_called(&functions[calls[i].function], calls[i].offset);
        if (!found) { rustcord_missing("Settings", "boxes"); return; }
        memcpy(calls[i].to, &found, sizeof found);
    }
    make_element = rustcord_called(&functions[SECTION_USER], SYSTEM(0xd0, 0xfd));
    // Where the view keeps the open page: the function reads it before anything else of that kind, in one of two ways.
    page_offset = rustcord_number(&functions[DRAW_PAGE], SYSTEM("41 8a 84 24|41 0f b6 84 24", "8a 83"));
    if (!make_element || !page_offset) { rustcord_missing("Settings", "open page"); return; }
    rustcord_replace(functions, FUNCTIONS);
    add_section();
}
