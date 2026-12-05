const assert = require("node:assert/strict");
const path = require("node:path");

const values = new Map();
global.localStorage = {
  getItem(key) {
    return values.has(key) ? values.get(key) : null;
  },
  setItem(key, value) {
    values.set(key, String(value));
  },
};

const createSramSmokeModule = require(path.resolve(process.argv[2]));

createSramSmokeModule()
  .then(() => {
    const key = "oot-decomp-gc-eu-mq-sram-v1";
    const encoded = values.get(key);
    assert.ok(encoded, "SRAM image was not persisted to localStorage");

    const bytes = Buffer.from(encoded, "base64");
    assert.equal(bytes.length, 0x8000, "saved SRAM image must be 32 KiB");

    for (let i = 0; i < 64; i++) {
      assert.equal(bytes[0x1234 + i], (i * 37 + 11) & 0xff, `wrong saved byte at ${i}`);
    }

    assert.equal(bytes[0], 0, "unwritten SRAM bytes should remain zero");
    console.log("PASS: browser SRAM persists the original 32 KiB image in localStorage");
  })
  .catch((error) => {
    console.error(error);
    process.exitCode = 1;
  });
