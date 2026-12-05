#ifndef WEB_PORT_OS_VI_WEB_H
#define WEB_PORT_OS_VI_WEB_H

#include "ultra64.h"

void WebOS_Init(void);
void WebOS_OnFrame(void);
s32 WebOS_PostEvent(OSEvent event);

#endif
