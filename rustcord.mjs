import { execFileSync } from "node:child_process";
import { readdirSync, readFileSync, renameSync, rmSync, statSync, writeFileSync } from "node:fs";
import { join } from "node:path";

if (process.platform !== "linux" || process.arch !== "x64") {
    throw new Error("RustCord only supports Linux x64 for now.");
}

const root = import.meta.dirname;
const build = join(root, "build");
const fresh = `${build}.new`;

// Downloads Phoenix from Discord and removes the access gate.
execFileSync(
    process.execPath,
    [join(root, "vendor/phoenix-patcher/scripts/patchDesktop.ts"), "--output", fresh, "--force"],
    { stdio: "inherit" }
);

const host = join(fresh, "bin/discord-phoenix");
const { mode } = statSync(host);
const bytes = readFileSync(host);
for (const file of readdirSync(join(root, "plugins")).filter(file => file.endsWith(".mjs"))) {
    const { default: patch } = await import(join(root, "plugins", file));
    console.log(`${file}: ${patch(bytes)} patches`);
}
writeFileSync(host, bytes, { mode });

// Plugins written in C are preloaded into Phoenix.
const sources = readdirSync(join(root, "plugins")).filter(file => file.endsWith(".c"));
if (sources.length) {
    execFileSync(
        "gcc",
        ["-shared", "-fPIC", "-O2", "-fexceptions", "-o", join(fresh, "rustcord.so"), ...sources.map(file => join(root, "plugins", file))],
        { stdio: "inherit" }
    );
    writeFileSync(
        join(fresh, "DiscordDevelopment"),
        '#!/bin/sh\ndir="$(dirname "$(readlink -f "$0")")"\nLD_PRELOAD="$dir/rustcord.so" exec "$dir/bin/discord-phoenix" "$@"\n'
    );
}

rmSync(build, { recursive: true, force: true });
renameSync(fresh, build);
console.log(`Ready: ${join(build, "DiscordDevelopment")}`);
