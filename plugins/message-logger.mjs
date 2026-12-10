// Phoenix only removes a message when the gateway event name matches. We break that
// comparison, so deletions look like an unknown event and the message stays on screen.
// shortcut: no "deleted" marker, no edit history, nothing saved to disk; needs real code injection.
function replaceAll(bytes, find, replacement, accept = () => true) {
    let count = 0;
    for (let at = bytes.indexOf(find); at >= 0; at = bytes.indexOf(find, at + 1)) {
        if (!accept(at)) continue;
        bytes.write(replacement, at + find.length - replacement.length, "latin1");
        count++;
    }
    return count;
}

// Phoenix fills its event map at startup from a table of { name, length, handler } entries.
// Shortening the length registers "MESSAGE_DELET", so the real event finds no handler.
function unregisterDeletes(bytes) {
    const number = at => Number(bytes.readBigUInt64LE(at));

    const segments = [];
    for (let i = 0; i < bytes.readUInt16LE(0x38); i++) {
        const at = number(0x20) + i * 56;
        if (bytes.readUInt32LE(at) === 1) {
            segments.push({ offset: number(at + 8), address: number(at + 16), size: number(at + 32) });
        }
    }
    const fileOffset = address => {
        const segment = segments.find(({ address: start, size }) => address >= start && address < start + size);
        return segment ? address - segment.address + segment.offset : -1;
    };

    // The table's pointers only exist as R_X86_64_RELATIVE relocations.
    const pointers = new Map();
    for (let i = 0; i < bytes.readUInt16LE(0x3c); i++) {
        const section = number(0x28) + i * bytes.readUInt16LE(0x3a);
        if (bytes.readUInt32LE(section + 4) !== 4) continue;
        const start = number(section + 24);
        for (let at = start; at < start + number(section + 32); at += 24) {
            if (number(at + 8) === 8) pointers.set(number(at), number(at + 16));
        }
    }

    const isEntry = (address, name) => {
        const text = fileOffset(pointers.get(address) ?? -1);
        const length = fileOffset(address + 8);
        return (
            text >= 0 &&
            length >= 0 &&
            number(length) === name.length &&
            bytes.toString("latin1", text, text + name.length) === name
        );
    };
    let count = 0;
    for (const address of pointers.keys()) {
        const handler = pointers.get(address + 16);
        if (handler === undefined || handler !== pointers.get(address + 40)) continue;
        if (!isEntry(address, "MESSAGE_DELETE") || !isEntry(address + 24, "MESSAGE_DELETE_BULK")) continue;
        for (const entry of [address, address + 24]) {
            const length = fileOffset(entry + 8);
            bytes.writeUInt8(bytes.readUInt8(length) - 1, length);
            count++;
        }
    }
    return count;
}

export default function messageLogger(bytes) {
    // movabs reg, "E_DELETE": the tail of MESSAGE_DELETE. The register is the opcode's low bits.
    let single = 0;
    let incremented = 0;
    for (let register = 0xb8; register <= 0xbf; register++) {
        for (const rex of [0x48, 0x49]) {
            const find = Buffer.concat([Buffer.from([rex, register]), Buffer.from("E_DELETE")]);
            single += replaceAll(bytes, find, "E_RCKEEP");
            // Some sites load "D_DELETE" and increment it into "E_DELETE".
            const derived = Buffer.concat([Buffer.from([rex, register]), Buffer.from("D_DELETE")]);
            const increment = Buffer.from([rex, 0xff, register + 8]);
            incremented += replaceAll(bytes, derived, "D_RCKEEP", at => bytes.subarray(at + 10, at + 13).equals(increment));
        }
    }
    // MESSAGE_DELETE_BULK is compared 16 bytes at a time against an aligned constant.
    const bulk = replaceAll(
        bytes,
        Buffer.from("MESSAGE_DELETE_B"),
        "MESSAGE_RCKEEP_B",
        at => at % 16 === 0 && bytes.toString("latin1", at + 16, at + 19) !== "ULK"
    );
    const unregistered = unregisterDeletes(bytes);
    if (unregistered !== 2 || !single || !incremented || !bulk) {
        throw new Error("message-logger does not support this Phoenix version.");
    }
    return single + incremented + bulk + unregistered;
}
