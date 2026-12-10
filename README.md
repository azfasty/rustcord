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
| `message-logger` | Keeps deleted messages on screen, in red. Messages received before RustCord started get a red "Message deleted" embed instead. Bulk deletions are kept but not marked. No edit history, and everything is lost on reload. |

A patch plugin is a `.mjs` file in `plugins/` whose default export receives the Phoenix executable as a `Buffer`, edits it in place, returns how many patches it made, and throws if it finds nothing to patch. `.c` files in `plugins/` are compiled and preloaded into Phoenix. Delete a plugin's files to disable it.

## Warning

RustCord is not affiliated with Discord. It modifies their client, which may get your account banned. No Discord files are in this repository: they are downloaded from Discord's servers.

The download and access gate patch come from [DiscordPhoenixPatcher](https://github.com/Vendicated/DiscordPhoenixPatcher) by Vendicated, included as a submodule.
