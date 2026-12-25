# RustCord

Plugins for the new Discord on Linux and Windows, the native client written in Rust. RustCord loads into the official client when it starts: there is no separate client, and Discord's files do not change.

> [!IMPORTANT]
> Made for Discord **2.0.102170** on Windows, and up to **2.0.102204** on Linux. Both x64 only. Discord updates can break plugins. You then get a notification that lists the ones that do not work.

## Install

### Linux

You need gcc, git, curl and Discord installed from its package, not from Flatpak or Snap.

```sh
git clone https://github.com/azfasty/rustcord
cd rustcord
./install.sh
```

Quit Discord, then start it from the app menu. To remove RustCord, run `./install.sh --remove`.

### Windows

1. Download [RustCord.exe](https://github.com/azfasty/rustcord/releases/latest/download/RustCord.exe) and open it.
2. Quit Discord, also next to the clock, then start it as you always do.

To remove RustCord, open `RustCord.exe` again, or use the apps page of the Windows settings.

RustCord is not signed, so Windows says that it does not know its publisher: More info, then Run anyway. An antivirus may not like it either, because it loads a library into another program. If you do not want to trust a file, [compile it yourself](#compile-it-for-windows).

### Restarts and crashes

RustCord stays when Discord restarts itself, with Ctrl+R or after an update. If Discord crashes twice in a row just after it started, it starts once without RustCord, so that an update can never lock you out.

### Updates

RustCord keeps itself up to date. It looks for a new version on GitHub:

- when Discord starts, at most once an hour. The new version is installed at once, before Discord opens.
- every hour. A notification then tells you that RustCord was updated, and a click on it restarts Discord.
- when you click Check for Updates in the settings.

When an update brings new plugins, Discord's What's New window shows them once. If you changed the code of RustCord, it does not update itself, so your changes are never replaced.

## Settings

Discord's settings get a RustCord section with three pages.

**RustCord** has a card to support the project, check for updates and see the source code. Below, there are buttons to edit your QuickCSS, open the settings folder, reload the badges and restart Discord, the names of RustCord's supporters, and three switches, all on:

| Setting | What it does |
| ------- | ------------ |
| Enable Custom CSS | Applies the colors of your QuickCSS |
| Block Discord Analytics | Stops the tracking events, the metrics and the crash reports |
| Automatic Updates | Looks for a new version when Discord starts and every hour, and installs it |

**Plugins** has a switch for each plugin. Your choices and your QuickCSS are in `~/.config/rustcord`, which is `%APPDATA%\rustcord` on Windows.

**Profile Presets** is the page of [ProfilePresets](#profilepresets).

### QuickCSS

This Discord is not a web page, so it has no real CSS. Its themes give colors the same names as the website though, and RustCord can change those:

```css
:root {
    --background-base-lowest: #11111b;
    --background-base-low: rgb(30, 30, 46);
    --text-default: hsl(226, 64%, 88%);
    --text-strong: var(--text-default);
}
```

Only `--name: color;` lines work, with `#hex`, `rgb()`, `hsl()` and `var()`. Selectors are ignored. Restart Discord to see a change.

### Badges

<img src="badges/owner.png" width="32" alt="RustCord Owner"> <img src="badges/pancake.png" width="32" alt="Pancake"> <img src="badges/egg.png" width="32" alt="Egg Hunter">

[`badges/badges.json`](badges/badges.json) says who has which badge and which decoration around their avatar. Everyone with RustCord sees the badges on profiles, next to Discord's own, and the decorations everywhere.

```json
{
    "badges": {
        "pancake": { "text": "Pancake", "image": "pancake.png", "link": "https://example.com" }
    },
    "users": {
        "1440445626939736135": ["pancake"]
    },
    "decorations": {
        "1440445626939736135": "flames"
    },
    "top supporters": ["Alice"],
    "supporters": ["Bob", "Carol"]
}
```

- `text` shows when the mouse is over the badge.
- `image` is a file of the `badges` folder, or a full address. A square PNG of 128 pixels works well. GIF, WebP and APNG files can be animated.
- `link` is optional, and opens when the badge is clicked.
- `users` has the id of each user, with their badges in order.
- `decorations` has the id of each user, with a name of up to 8 lowercase letters, digits and dashes. `flames` is `badges/decorations/flames.webp` on profiles, where it can be animated, and `flames.png` in lists. Both are squares of 240 pixels, with the avatar in the 200 pixels of the middle.
- `top supporters` and `supporters` are the names on the RustCord page of the settings.

To make a decoration from a transparent GIF, with ImageMagick:

```sh
mkdir -p badges/decorations
magick flames.gif -coalesce -resize 240x240 badges/decorations/flames.webp
magick 'badges/decorations/flames.webp[0]' badges/decorations/flames.png
```

RustCord downloads this list from GitHub when Discord starts, and again at most every 10 minutes when a profile opens. Refresh Badges does it at once. GitHub itself can take 5 minutes to show a change.

## Plugins

| Plugin | Default | What it does |
| ------ | ------- | ------------ |
| MessageLogger | on | Keeps deleted messages and the old versions of edited ones |
| SilentTyping | on | Nobody sees that you are typing |
| NoReplyMention | off | Replies do not ping, unless you turn the ping on for that reply |
| ClearURLs | off | Removes trackers from the links you send |
| AnonymiseFileNames | off | Gives random names to the files you send |
| Unindent | off | Removes the extra indentation of the code blocks you send |
| SendTimestamps | off | Turns a time in backticks, such as `14:30`, into one that everyone sees in their own time zone |
| PlatformViewer | on | Shows next to names if people are on a computer, a phone, a browser, a console or a VR headset. The color of each icon is their status there |
| RelationshipNotifier | on | Sends a notification when a friend removes you, or when you are removed from a server or a group. If Discord was closed, it tells you when it starts |
| CallTimer | on | Shows for how long you have been in a voice channel or a call, next to "Voice Connected" |
| ReadAllNotifications | on | Adds a button at the top of Discord, next to the inbox, that marks all your servers as read |
| NoF1 | on | F1 no longer opens the help center in your browser. The `?` button at the top still does |
| NewSessions | on | Shows a message in Discord when a new device logs in to one of your accounts, with the device and its place. If Discord was closed, it tells you when it starts |
| ProfilePresets | on | Saves your whole profile, and puts it back later in one click. It has [its own page](#profilepresets) in the settings |

### MessageLogger

- Deleted messages stay in red, with their images in gray.
- Old versions of an edited message are shown above it, in gray.
- Right-click a message for Toggle Deleted Highlight and Clear Message History.
- Right-click a channel or a conversation for Clear Message Log, which clears all its logs.

Logs are lost when Discord closes. Edits of your own messages and of bots are not logged.

### ProfilePresets

A preset has your display name and its style, pronouns, about me, avatar, banner, colors, decoration, nameplate, profile effect and server tag. Save Current Profile makes one, and Apply gives it to the account that you are using.

- Each preset is a folder of `~/.config/rustcord/presets`. Rename the folder to rename the preset, or copy it to make another one.
- To use another picture, replace `avatar.png` or `banner.png`, or add a GIF, JPEG or WebP file with the same name. To change the texts, edit `profile.json`. A line that you remove from it does not change your profile.
- Discord limits how often you can change your name and your pictures, so only what is different is sent.
- If Discord refuses something, such as a banner without Nitro, RustCord shows why and still changes the rest.

### Good to know

- ClearURLs, Unindent and SendTimestamps do not change the messages you edit.
- AnonymiseFileNames hides the name from other people, not from Discord.
- On Linux, the notifications need `notify-send`, and a desktop that lets you click them.
- RelationshipNotifier keeps the names of your friends, servers and groups in `~/.config/rustcord`, only on your computer. It cannot know what you remove from another device, so it tells you that too.
- NewSessions looks at the same list of devices as the Devices page of Discord's settings, every 15 minutes and when a device connects. The first time, it takes all of them as yours. Their codes are kept in `~/.config/rustcord`, only on your computer. If you do not know a device, log it out on that page and change your password.
- ReadAllNotifications does what Mark As Read does on each server. Your private messages stay unread.

## How it works

On Linux, `install.sh` compiles `plugins/` into one library, and copies Discord's app menu entry to your home folder so that it preloads the library.

On Windows, `RustCord.exe` copies itself to `%LOCALAPPDATA%\RustCord` and downloads the library, `rustcord.dll`. Discord's shortcuts, its links and its entry in the startup apps then open Discord through `RustCord.exe`, which loads the library before Discord starts. Removing RustCord gives them back as they were.

In Discord, `plugins/rustcord.c` finds the functions that the plugins need by how their code starts, then sends their calls to the plugins. An update can change that code, which is why it can break them.

`update.sh` is installed next to the library. It keeps its own copy of this repository, and runs `install.sh` from there when `plugins/` changes on GitHub. On Windows, `RustCord.exe` downloads the files that [GitHub compiled](.github/workflows/windows.yml) from the same code, and checks their SHA-256.

To add a plugin, put its `.c` file in `plugins/` and list it in `rustcord.h`, `rustcord.c` and `settings.c`.

Run the tests with `./tests/run.sh`. They do not need Discord.

### Compile it for Windows

This works on Linux, also in WSL, with Python and git. The same code always gives the same files.

```sh
python3 -m venv zig
zig/bin/pip install ziglang==0.17.1
ZIG=$PWD/zig/bin/python-zig windows/build.sh
```

Copy `RustCord.exe` and `rustcord.dll` from `build/windows` to one folder of your computer, and open `RustCord.exe`. It installs that library, and never replaces it with an update.

## Support

RustCord is free, and every plugin is for everyone. If you want to help, open a ticket on the [RustCord server](https://discord.gg/RSkH6nmZUm). As a thank you, gifts of 7 € or more get a custom badge on your profile, for life. The top supporters can have an animated one, and a decoration around their avatar. Names that look like staff, such as "moderator", are refused.

## Warning

RustCord is not affiliated with Discord. It modifies their client while it runs, which may get your account banned. This repository contains no Discord files.

## Credits

The first versions were built with [DiscordPhoenixPatcher](https://github.com/Vendicated/DiscordPhoenixPatcher) by Vendicated.
