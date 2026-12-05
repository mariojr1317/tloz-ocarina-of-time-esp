#include <string.h>

#include "web/port/padmgr_web.h"
#include "libu64/pad.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_KEEPALIVE EMSCRIPTEN_KEEPALIVE
#else
#define WEB_KEEPALIVE
#endif

/*
 * The browser stores the latest controller state here. JS updates it from
 * keyboard events and navigator.getGamepads(); game code reads it through the
 * same PadMgr_RequestPadData function used on console.
 */
static OSContPad sWebPads[MAXCONTROLLERS];

static s32 WebPadMgr_ClampStick(s32 value) {
    if (value > 80) {
        return 80;
    }
    if (value < -80) {
        return -80;
    }
    return value;
}

WEB_KEEPALIVE void WebPadMgr_SetController(s32 port, s32 buttons, s32 stickX, s32 stickY) {
    OSContPad* pad;

    if (port < 0 || port >= MAXCONTROLLERS) {
        return;
    }

    pad = &sWebPads[port];
    pad->button = (u16)buttons;
    pad->stick_x = (s8)WebPadMgr_ClampStick(stickX);
    pad->stick_y = (s8)WebPadMgr_ClampStick(stickY);
    pad->errno = 0;
}

/*
 * There is no Joybus/SI device in a browser. Polling is frame-based and runs
 * synchronously when the game requests its input for the current frame.
 */
static void WebPadMgr_Poll(PadMgr* padMgr) {
    s32 i;

    for (i = 0; i < MAXCONTROLLERS; i++) {
        Input* input = &padMgr->inputs[i];
        OSContPad* current = &sWebPads[i];
        u16 changedButtons;

        input->prev = input->cur;
        input->cur = *current;

        changedButtons = input->prev.button ^ input->cur.button;
        input->press.button = input->cur.button & changedButtons;
        input->rel.button = input->prev.button & changedButtons;

        input->press.stick_x = (s8)(input->cur.stick_x - input->prev.stick_x);
        input->press.stick_y = (s8)(input->cur.stick_y - input->prev.stick_y);

        PadUtils_UpdateRelXY(input);
    }
}

void PadMgr_Init(PadMgr* padMgr, OSMesgQueue* serialEventQueue, IrqMgr* irqMgr, OSId id, OSPri priority,
                 void* stack) {
    s32 i;

    (void)serialEventQueue;
    (void)id;
    (void)priority;
    (void)stack;

    memset(padMgr, 0, sizeof(*padMgr));
    memset(sWebPads, 0, sizeof(sWebPads));

    /*
     * Keep the existing structure layout and controller count. The browser
     * adapter deliberately does not start the console-only Joybus worker.
     */
    padMgr->irqMgr = irqMgr;
    padMgr->nControllers = MAXCONTROLLERS;

    for (i = 0; i < MAXCONTROLLERS; i++) {
        PadUtils_Init(&padMgr->inputs[i]);
    }
}

void PadMgr_RequestPadData(PadMgr* padMgr, Input* inputs, s32 gameRequest) {
    s32 i;

    if (gameRequest) {
        WebPadMgr_Poll(padMgr);

        for (i = 0; i < MAXCONTROLLERS; i++) {
            Input* source = &padMgr->inputs[i];

            inputs[i] = *source;

            /* Match the console implementation: consume one-frame events once. */
            source->press.button = 0;
            source->press.stick_x = 0;
            source->press.stick_y = 0;
            source->rel.button = 0;
        }
    } else {
        for (i = 0; i < MAXCONTROLLERS; i++) {
            Input* output = &inputs[i];
            Input* source = &padMgr->inputs[i];
            u16 changedButtons;

            output->prev = output->cur;
            output->cur = source->cur;

            changedButtons = output->prev.button ^ output->cur.button;
            output->press.button = output->cur.button & changedButtons;
            output->rel.button = output->prev.button & changedButtons;
            PadUtils_UpdateRelXY(output);

            output->press.stick_x += (s8)(output->cur.stick_x - output->prev.stick_x);
            output->press.stick_y += (s8)(output->cur.stick_y - output->prev.stick_y);
        }
    }
}

/* Browser Gamepad vibration is handled by the JS host when it is available. */
void PadMgr_RumbleStop(PadMgr* padMgr) {
    memset((void*)padMgr->rumbleEnable, 0, sizeof(padMgr->rumbleEnable));
    memset(padMgr->rumbleTimer, 0, sizeof(padMgr->rumbleTimer));
}

void PadMgr_RumbleReset(PadMgr* padMgr) {
    padMgr->rumbleOffTimer = 3;
}

void PadMgr_RumbleSetSingle(PadMgr* padMgr, u32 port, u32 rumble) {
    if (port < MAXCONTROLLERS) {
        padMgr->rumbleEnable[port] = rumble != 0;
    }
    padMgr->rumbleOnTimer = 240;
}

void PadMgr_RumbleSet(PadMgr* padMgr, u8* enable) {
    s32 i;

    for (i = 0; i < MAXCONTROLLERS; i++) {
        padMgr->rumbleEnable[i] = enable[i] != 0;
    }
    padMgr->rumbleOnTimer = 240;
}
