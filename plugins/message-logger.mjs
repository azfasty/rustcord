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

export default function messageLogger(bytes) {
    // movabs reg, "E_DELETE": the tail of MESSAGE_DELETE. The register is the opcode's low bits.
    let single = 0;
    for (let register = 0xb8; register <= 0xbf; register++) {
        for (const rex of [0x48, 0x49]) {
            const find = Buffer.concat([Buffer.from([rex, register]), Buffer.from("E_DELETE")]);
            single += replaceAll(bytes, find, "E_RCKEEP");
        }
    }
    // MESSAGE_DELETE_BULK is compared 16 bytes at a time against an aligned constant.
    const bulk = replaceAll(
        bytes,
        Buffer.from("MESSAGE_DELETE_B"),
        "MESSAGE_RCKEEP_B",
        at => at % 16 === 0 && bytes.toString("latin1", at + 16, at + 19) !== "ULK"
    );
    if (!single || !bulk) {
        throw new Error("message-logger does not support this Phoenix version.");
    }
    return single + bulk;
}
