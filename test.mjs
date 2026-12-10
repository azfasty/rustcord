import assert from "node:assert/strict";
import messageLogger from "./plugins/message-logger.mjs";

const pad = Buffer.alloc(16);
const instruction = Buffer.concat([Buffer.from([0x48, 0xb9]), Buffer.from("E_DELETE")]);
const bytes = Buffer.concat([Buffer.from("MESSAGE_DELETE_B"), pad, instruction, Buffer.from("xMESSAGE_DELETE_BULK E_DELETE")]);
const { length } = bytes;
assert.equal(messageLogger(bytes), 2);
assert.equal(bytes.length, length);
assert.equal(bytes.toString("latin1", 0, 16), "MESSAGE_RCKEEP_B");
assert.equal(bytes.toString("latin1", 34, 42), "E_RCKEEP");
assert.ok(bytes.includes("xMESSAGE_DELETE_BULK E_DELETE"), "display strings must stay intact");
assert.throws(() => messageLogger(Buffer.alloc(64)), /does not support/);
