#ifndef WEB_PORT_OS_THREAD_WEB_H
#define WEB_PORT_OS_THREAD_WEB_H

#include "ultra64.h"

void WebThread_Init(void);
void WebThread_Pump(void);
void WebThread_YieldCurrent(void);

#endif
