import assert from "node:assert/strict";
import messageLogger from "./plugins/message-logger.mjs";

// Minimal ELF: one segment mapped at 0x1000, one relocation section, one two-entry event table.
const elf = Buffer.alloc(0x400);
const put = (at, value) => elf.writeBigUInt64LE(BigInt(value), at);
put(0x20, 0x40);
elf.writeUInt16LE(1, 0x38);
elf.writeUInt32LE(1, 0x40);
put(0x50, 0x1000);
put(0x60, elf.length);
put(0x28, 0x80);
elf.writeUInt16LE(64, 0x3a);
elf.writeUInt16LE(1, 0x3c);
elf.writeUInt32LE(4, 0x84);
put(0x98, 0x100);
put(0xa0, 4 * 24);
[[0x1200, 0x1300], [0x1210, 0x1390], [0x1218, 0x1320], [0x1228, 0x1390]].forEach(([address, target], i) => {
    put(0x100 + i * 24, address);
    put(0x108 + i * 24, 8);
    put(0x110 + i * 24, target);
});
put(0x208, 14);
put(0x220, 19);
elf.write("MESSAGE_DELETE", 0x300);
elf.write("MESSAGE_DELETE_BULK", 0x320);

const pad = Buffer.alloc(16);
const instruction = Buffer.concat([Buffer.from([0x48, 0xb9]), Buffer.from("E_DELETE")]);
const load = Buffer.concat([Buffer.from([0x48, 0xbe]), Buffer.from("D_DELETE")]);
const derived = Buffer.concat([load, Buffer.from([0x48, 0xff, 0xc6])]); // movabs rsi; inc rsi
const bytes = Buffer.concat([elf, Buffer.from("MESSAGE_DELETE_B"), pad, instruction, derived, load, Buffer.from("xMESSAGE_DELETE_BULK E_DELETE")]);
const { length } = bytes;
assert.equal(messageLogger(bytes), 5);
assert.equal(bytes.length, length);
assert.equal(bytes.toString("latin1", elf.length + 0, elf.length + 16), "MESSAGE_RCKEEP_B");
assert.equal(bytes.toString("latin1", elf.length + 34, elf.length + 42), "E_RCKEEP");
assert.equal(bytes.toString("latin1", elf.length + 44, elf.length + 52), "D_RCKEEP");
assert.equal(bytes.toString("latin1", elf.length + 57, elf.length + 65), "D_DELETE", "other events must stay intact");
assert.equal(bytes[0x208], 13);
assert.equal(bytes[0x220], 18);
assert.ok(bytes.includes("xMESSAGE_DELETE_BULK E_DELETE"), "display strings must stay intact");
assert.throws(() => messageLogger(Buffer.alloc(1024)), /does not support/);
