# RustCord

Adds plugins to Discord Phoenix, Discord's native Rust client. Linux x64 only, experimental.

```sh
git clone --recurse-submodules https://github.com/azfasty/rustcord
cd rustcord
node rustcord.mjs
./build/DiscordDevelopment
```

Needs Node.js 24 or newer and gcc. Run `node rustcord.mjs` again to update.

## Plugins

| Plugin | What it does |
| ------ | ------------ |
| `message-logger` | Keeps deleted messages on screen, in red with their images in gray, and shows the old versions of edited messages above the new one, in gray. Right-click a message to hide, show or clear its log, or a channel to clear all its logs. Deleted messages it never saw get a red "Message deleted" embed instead. Your own and bots' messages have no edit history. Everything is lost on restart. |
| `silent-typing` | Nobody sees that you are typing. |
| `no-reply-mention` | Replies do not ping the person, unless you turn the ping on for that reply. Off by default. |
| `clear-urls` | Removes trackers from the links you send, but not from the messages you edit. Off by default. |
| `anonymise-file-names` | Replaces the names of the files you send with random letters. Discord itself still sees the real name. Off by default. |
| `unindent` | Removes the extra indentation of the code blocks you send. Off by default. |

Turn them on and off in Phoenix's settings, on the "Plugins" page.

A patch plugin is a `.mjs` file in `plugins/` whose default export receives the Phoenix executable as a `Buffer`, edits it in place, returns how many patches it made, and throws if it finds nothing to patch. `.c` files in `plugins/` are compiled and preloaded into Phoenix. A plugin with a switch is listed in `plugins/rustcord.h` and `plugins/settings.c`.

## Warning

RustCord is not affiliated with Discord. It modifies their client, which may get your account banned. No Discord files are in this repository: they are downloaded from Discord's servers.

The download and access gate patch come from [DiscordPhoenixPatcher](https://github.com/Vendicated/DiscordPhoenixPatcher) by Vendicated, included as a submodule.
