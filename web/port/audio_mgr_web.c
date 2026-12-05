#include <string.h>

#include "audiomgr.h"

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
