#ifndef WEB_PORT_OS_SP_WEB_H
#define WEB_PORT_OS_SP_WEB_H

#include "ultra64.h"
#include "web/port/rsp_gbi_web.h"

s32 WebSp_GetLastResult(void);
s32 WebSp_GetLastVertexCount(void);
s32 WebSp_GetLastUnsupportedCount(void);
uintptr_t WebSp_GetLastVertices(void);

#endif
