# RustCord

Plugins for the new Discord on Linux, the native client written in Rust. RustCord loads into the official client when it starts: there is no separate client, and Discord's files do not change.

> [!IMPORTANT]
> Made for Discord **2.0.101989**, Linux x64. Discord updates can break plugins. You then get a notification that lists the ones that do not work.

## Install

You need gcc and Discord installed from its package, not from Flatpak or Snap.

```sh
git clone https://github.com/azfasty/rustcord
cd rustcord
./install.sh
```

Quit Discord, then start it from the app menu. To update RustCord, run `git pull` and `./install.sh` again. To remove it, run `./install.sh --remove`.

When Discord restarts itself after an update, RustCord is not loaded. Quit it and start it from the app menu again.

## Plugins

Turn them on or off in Discord's settings, on the Plugins page.

| Plugin | Default | What it does |
| ------ | ------- | ------------ |
| MessageLogger | on | Keeps deleted messages and the old versions of edited ones |
| SilentTyping | on | Nobody sees that you are typing |
| NoReplyMention | off | Replies do not ping, unless you turn the ping on for that reply |
| ClearURLs | off | Removes trackers from the links you send |
| AnonymiseFileNames | off | Gives random names to the files you send |
| Unindent | off | Removes the extra indentation of the code blocks you send |

### MessageLogger

- Deleted messages stay in red, with their images in gray.
- Old versions of an edited message are shown above it, in gray.
- Right-click a message to hide or clear its log, or a channel to clear all its logs.

Logs are lost when Discord closes. Edits of your own messages and of bots are not logged.

### Good to know

- ClearURLs does not change the messages you edit.
- AnonymiseFileNames hides the name from other people, not from Discord.

## How it works

`install.sh` compiles `plugins/` into one library, and copies Discord's app menu entry to your home folder so that it preloads the library. In Discord, `plugins/rustcord.c` finds the functions that the plugins need by how their code starts, then sends their calls to the plugins. An update can change that code, which is why it can break them.

To add a plugin, put its `.c` file in `plugins/` and list it in `rustcord.h`, `rustcord.c` and `settings.c`.

Run the tests with `./tests/run.sh`. They do not need Discord.

## Warning

RustCord is not affiliated with Discord. It modifies their client while it runs, which may get your account banned. This repository contains no Discord files.

## Credits

The first versions were built with [DiscordPhoenixPatcher](https://github.com/Vendicated/DiscordPhoenixPatcher) by Vendicated.
