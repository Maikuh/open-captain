import assert from "node:assert/strict";
import * as messages from "../editor/lib/midi-messages.ts";
const assertBytes = (actual: ArrayLike<number>, expected: number[]) => assert.deepEqual(Array.from(actual), expected);

assertBytes(messages.channelMessage("cc", 1, 80, 127), [0xb0, 80, 127]);
assertBytes(messages.channelMessage("pc", 16, 127), [0xcf, 127]);
assert.throws(() => messages.channelMessage("cc", 0, 80, 127), /channel/);
assert.throws(() => messages.channelMessage("cc", 16, 128, 127), /number/);
assert.throws(() => messages.channelMessage("cc", 16, 80, 1.5), /value/);

assertBytes(messages.readSysEx("0xf0, 7e 7F\n06 01 F7"), [0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7]);
assert.equal(messages.readSysEx("F0 " + "7F ".repeat(62) + "F7").length, 64);
assert.throws(() => messages.readSysEx("F0 " + "7F ".repeat(63) + "F7"), /64 bytes/);
assert.throws(() => messages.readSysEx("F0 80 F7"), /00–7F/);
assert.throws(() => messages.readSysEx("F0 7F F7 F0 7F F7"), /00–7F/);
assert.throws(() => messages.readSysEx("F0 7F"), /ending with F7/);
assert.throws(() => messages.readSysEx("F0 FF7 F7"), /two hex digits/);

const amber = messages.ledTestMessage("E", "#ffa001");
assertBytes(amber, [0xf0, 0, 4, 16, 10, 127, 80, 0, 127, 80, 0, 127, 80, 0, 0xf7]);
assert.equal(messages.ledTestMessage("A", "#000000")[4], 6);
assert.throws(() => messages.ledTestMessage("0", "#ffffff"), /switch/);
assert.throws(() => messages.ledTestMessage("E", "#ffff"), /color/);
assertBytes(messages.ledTestMessage("E", "#000000"), [0xf0, 0, 4, 16, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xf7]);
assertBytes(messages.switchEventMessage(16, "E", 3), [0xbf, 10, 3]);
assertBytes(messages.switchEventMessage(1, "1", 2), [0xb0, 1, 2]);
assert.throws(() => messages.switchEventMessage(16, "E", 6), /gesture/);
assert.equal(messages.tapInterval(120), 500);
assert.equal(messages.tapInterval(20), 3000);
assert.equal(messages.tapInterval(500), 120);
assert.throws(() => messages.tapInterval(501), /20 to 500/);
assertBytes(messages.displayTextMessage(1, "A"),
  [176, 99, 79, 176, 98, 67, 176, 6, 2, 176, 6, 65, 176, 6, 1, 176, 99, 127, 176, 98, 127]);
assert.throws(() => messages.displayTextMessage(1, "Å"), /ASCII/);

const describe = (...bytes: number[]) => messages.describeMidi(Uint8Array.from(bytes));
assert.equal(describe(0xb0, 80, 127), "CC 80 · value 127 · Ch 1");
assert.equal(describe(0xcf, 5), "Program Change 5 · Ch 16");
assert.equal(describe(0x90, 60, 127), "Note On 60 · velocity 127 · Ch 1");
assert.equal(describe(0x92, 60, 0), "Note Off 60 · velocity 0 · Ch 3");
assert.equal(describe(0xe0, 0, 64), "Pitch bend 0 · Ch 1");
assert.equal(describe(0xf8), "Timing clock");
assert.equal(describe(...amber), "SysEx · 15 bytes · LED feedback for switch E");
assert.equal(describe(0xf0, 0x7e, 0x7f, 6, 1, 0xf7), "SysEx · 6 bytes · ID 7E");
assert.equal(describe(0xf0, 0x7d, 0x4f, 0x43, 1, 0xf7), "Open Captain MIDI diagnostics request");
assert.equal(describe(0xf0, 0x7d, 0x4f, 0x43, 2, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0,
  0, 0, 1, 0, 0, 127, 127, 127, 127, 15, 0xf7),
"USB TX drops 1 · DIN/RF TX drops 129 · DIN/RF RX overruns 16384 · Max poll gap 4294967295 µs");
assert.equal(describe(0xf0, 0x7d, 0x4f, 0x43, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0,
  3, 0, 0, 0, 0, 0xf7),
"USB TX drops 0 · DIN/RF TX drops 0 · DIN/RF RX overruns 0 · Max poll gap 9 µs · Commands dropped 3");
assert.match(describe(0xf0, 0x7d, 0x4f, 0x43, 2, ...Array(25).fill(0), 7, 0, 0, 0, 0, 0xf7), /Commands dropped 0 · Long SysEx cuts 7$/);
assert.deepEqual(messages.liveRequestMessage(true), [0xf0, 0x7d, 0x4f, 0x43, 3, 1, 0xf7]);
assert.deepEqual(messages.readLiveReport(Uint8Array.of(0xf0, 0x7d, 0x4f, 0x43, 4, 7, 1, 4, 16, 50, 0xf7), 100),
  { kind: "state", page: 7, held: 0x201, controlChannel: 16, brightness: 50 });
assert.deepEqual(messages.readLiveReport(Uint8Array.of(0xf0, 0x7d, 0x4f, 0x43, 5, 2, 32, 0, 0, 0, 64, 0, 0, 0, 0, 0xf7), 50),
  { kind: "ring", key: 1, colors: ["#800000", "#00ff00", "#000000"], brightness: 50 });
assert.equal(messages.readLiveReport(Uint8Array.of(0xf0, 0x7d, 0x4f, 0x43, 5, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xf7), 50), null);
assert.equal(messages.readLiveReport(Uint8Array.of(0xb0, 1, 2), 50), null);
assert.equal(messages.hexBytes([0xf0, 0, 4, 0x10]), "F0 00 04 10");
console.log("MIDI monitor encoding and decoding checks passed.");
