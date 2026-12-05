#include <string.h>

#include "audiomgr.h"
#include "audio.h"

/* First browser bootstrap is deliberately silent; no fake audio is generated. */
static AudioMgr* sWebAudioMgr;

void AudioMgr_Init(AudioMgr* audioMgr, void* stack, OSPri priority, OSId id, Scheduler* scheduler, IrqMgr* irqMgr) {
    (void)stack;
    (void)priority;
    (void)id;
    if (audioMgr != NULL) {
        memset(audioMgr, 0, sizeof(*audioMgr));
        audioMgr->sched = scheduler;
        audioMgr->irqMgr = irqMgr;
    }
    sWebAudioMgr = audioMgr;
}

void AudioMgr_WaitForInit(AudioMgr* audioMgr) {
    (void)audioMgr;
}

void AudioMgr_StopAllSfx(void) {
    /* Audio DSP and audio-task emulation are not part of this bootstrap yet. */
}

/*
 * The browser render path is being brought up before the game's audio task.
 * Keep the original call sites safe and explicit rather than fabricating sound.
 */
static s8 sWebSoundOutputMode;

void Audio_Update(void) {
    /* Audio synthesis / sample DMA is not wired to Web Audio yet. */
}

void Audio_SetSoundOutputMode(s8 soundSetting) {
    sWebSoundOutputMode = soundSetting;
}
