#ifndef WEB_PORT_OS_VI_WEB_H
#define WEB_PORT_OS_VI_WEB_H

#include "ultra64.h"

void WebOS_Init(void);
void WebOS_OnFrame(void);
s32 WebOS_PostEvent(OSEvent event);
s32 WebOS_TimeLow(void);
s32 WebOS_CurrentRetraceCount(void);
s32 WebOS_Black(void);
s32 WebOS_ViFeatures(void);

#endif
