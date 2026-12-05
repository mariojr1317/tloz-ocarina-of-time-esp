#include <stdarg.h>
#include <string.h>

#include "fault.h"

/* Emscripten libc provides these; avoid pulling its stdio/WASI headers through the N64 libc include path. */
extern int snprintf(char* buffer, size_t size, const char* format, ...);
extern int vsnprintf(char* buffer, size_t size, const char* format, va_list args);

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
EM_JS(void, WebFault_Report, (const char* message), {
    console.error("[Ocarina WebPort] " + UTF8ToString(message));
});
#define WEB_FAULT_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_FAULT_EXPORT
static void WebFault_Report(const char* message) {
    (void)message;
}
#endif

static FaultClient* sFaultClients;
#if PLATFORM_GC
static FaultAddrConvClient* sFaultAddrConvClients;
#endif
static char sFaultMessage[512];
static s32 sFaultCursorX;
static s32 sFaultCursorY;
static u16 sFaultForeColor;
static u16 sFaultBackColor;
static u16 sFaultFontColor;

void Fault_Init(void) {
    sFaultClients = NULL;
#if PLATFORM_GC
    sFaultAddrConvClients = NULL;
#endif
    sFaultMessage[0] = '\0';
    sFaultCursorX = 0;
    sFaultCursorY = 0;
}

void Fault_SetFrameBuffer(void* frameBuffer, u16 width, u16 height) {
    (void)frameBuffer;
    (void)width;
    (void)height;
}

void Fault_WaitForInput(void) {
}

void Fault_AddClient(FaultClient* client, void* callback, void* arg0, void* arg1) {
    if (client == NULL) {
        return;
    }
    client->callback = callback;
    client->arg0 = arg0;
    client->arg1 = arg1;
    client->next = sFaultClients;
    sFaultClients = client;
}

void Fault_RemoveClient(FaultClient* client) {
    FaultClient** current = &sFaultClients;

    while (*current != NULL) {
        if (*current == client) {
            *current = client->next;
            client->next = NULL;
            return;
        }
        current = &(*current)->next;
    }
}

#if PLATFORM_GC
void Fault_AddAddrConvClient(FaultAddrConvClient* client, void* callback, void* arg) {
    if (client == NULL) {
        return;
    }
    client->callback = callback;
    client->arg = arg;
    client->next = sFaultAddrConvClients;
    sFaultAddrConvClients = client;
}

void Fault_RemoveAddrConvClient(FaultAddrConvClient* client) {
    FaultAddrConvClient** current = &sFaultAddrConvClients;

    while (*current != NULL) {
        if (*current == client) {
            *current = client->next;
            client->next = NULL;
            return;
        }
        current = &(*current)->next;
    }
}
#endif

void Fault_SetCursor(s32 x, s32 y) {
    sFaultCursorX = x;
    sFaultCursorY = y;
}

s32 Fault_Printf(const char* fmt, ...) {
    va_list args;
    s32 result;

    va_start(args, fmt);
    result = vsnprintf(sFaultMessage, sizeof(sFaultMessage), fmt, args);
    va_end(args);
    return result;
}

void Fault_DrawText(s32 x, s32 y, const char* fmt, ...) {
    va_list args;

    sFaultCursorX = x;
    sFaultCursorY = y;
    va_start(args, fmt);
    (void)vsnprintf(sFaultMessage, sizeof(sFaultMessage), fmt, args);
    va_end(args);
}

void Fault_InitDrawer(void) {
}

void Fault_SetForeColor(u16 color) {
    sFaultForeColor = color;
}

void Fault_SetBackColor(u16 color) {
    sFaultBackColor = color;
}

void Fault_SetFontColor(u16 color) {
    sFaultFontColor = color;
}

void Fault_SetCharPad(s8 padW, s8 padH) {
    (void)padW;
    (void)padH;
}

s32 Fault_VPrintf(const char* fmt, va_list args) {
    return vsnprintf(sFaultMessage, sizeof(sFaultMessage), fmt, args);
}

NORETURN void Fault_AddHungupAndCrashImpl(const char* exp1, const char* exp2) {
    snprintf(sFaultMessage, sizeof(sFaultMessage), "Fatal game assertion: %s | %s",
             (exp1 != NULL) ? exp1 : "(no expression)",
             (exp2 != NULL) ? exp2 : "(no detail)");
    WebFault_Report(sFaultMessage);
    __builtin_trap();
}

NORETURN void Fault_AddHungupAndCrash(const char* file, int line) {
    snprintf(sFaultMessage, sizeof(sFaultMessage), "Game thread hung up at %s:%d",
             (file != NULL) ? file : "(unknown file)", line);
    WebFault_Report(sFaultMessage);
    __builtin_trap();
}

WEB_FAULT_EXPORT const char* WebFault_GetLastMessage(void) {
    return sFaultMessage;
}
