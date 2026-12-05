const assert = require("node:assert/strict");
const createModule = require("./pad-smoke.js");

(async () => {
    const Module = await createModule();

    Module._PadSmoke_Init();

    // A + D-pad up, plus a stick movement. The values pass through the real
    // PadMgr adapter and the original PadUtils_UpdateRelXY implementation.
    Module._WebPadMgr_SetController(0, 0x8800, 50, -25);
    Module._PadSmoke_Poll();

    assert.equal(Module._PadSmoke_CurrentButtons(), 0x8800, "current buttons");
    assert.equal(Module._PadSmoke_PressedButtons(), 0x8800, "newly pressed buttons");
    assert.equal(Module._PadSmoke_ReleasedButtons(), 0, "no released buttons");
    assert.equal(Module._PadSmoke_StickX(), 50, "stick X");
    assert.equal(Module._PadSmoke_StickY(), -25, "stick Y");
    assert.equal(Module._PadSmoke_RelX(), 43, "deadzone-adjusted X");
    assert.equal(Module._PadSmoke_RelY(), -18, "deadzone-adjusted Y");

    // A second frame with no input must produce release edges exactly once.
    Module._WebPadMgr_SetController(0, 0, 0, 0);
    Module._PadSmoke_Poll();

    assert.equal(Module._PadSmoke_CurrentButtons(), 0, "buttons released");
    assert.equal(Module._PadSmoke_PressedButtons(), 0, "no new presses");
    assert.equal(Module._PadSmoke_ReleasedButtons(), 0x8800, "released button edges");

    // The next frame must not repeat the release edge.
    Module._PadSmoke_Poll();
    assert.equal(Module._PadSmoke_ReleasedButtons(), 0, "release edge is consumed");

    // Values outside the physical stick range are clamped by the bridge.
    Module._WebPadMgr_SetController(0, 0, 127, -127);
    Module._PadSmoke_Poll();
    assert.equal(Module._PadSmoke_StickX(), 80, "stick X clamped");
    assert.equal(Module._PadSmoke_StickY(), -80, "stick Y clamped");

    console.log("PASS: browser PadMgr adapter + original PadUtils input processing");
})().catch((error) => {
    console.error(error);
    process.exitCode = 1;
});
