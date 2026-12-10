# RustCord

Adds plugins to Discord Phoenix, Discord's native Rust client. Linux x64 only, experimental.

```sh
git clone --recurse-submodules https://github.com/azfasty/rustcord
cd rustcord
node rustcord.mjs
./build/DiscordDevelopment
```

Needs Node.js 24 or newer. Run `node rustcord.mjs` again to update.

## Plugins

| Plugin | What it does |
| ------ | ------------ |
| `message-logger` | Keeps deleted messages on screen. No "deleted" marker, no edit history, and they are lost on reload. |

A plugin is a file in `plugins/` whose default export receives the Phoenix executable as a `Buffer`, edits it in place, returns how many patches it made, and throws if it finds nothing to patch. Delete the file to disable it.

## Warning

RustCord is not affiliated with Discord. It modifies their client, which may get your account banned. No Discord files are in this repository: they are downloaded from Discord's servers.

The download and access gate patch come from [DiscordPhoenixPatcher](https://github.com/Vendicated/DiscordPhoenixPatcher) by Vendicated, included as a submodule.
