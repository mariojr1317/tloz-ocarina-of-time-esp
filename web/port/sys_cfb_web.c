#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "gfx.h"
#include "sys_cfb.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define WEB_CFB_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define WEB_CFB_EXPORT
#endif

/*
 * The N64 places two 16-bit framebuffers immediately below the system heap.
 * Reserve the same shape in linear wasm32 memory; the heap grows upward from
 * the symbol _buffersSegmentEnd and the framebuffers occupy the top of it.
 */
#define WEB_CFB_MEMORY_SIZE (16U * 1024U * 1024U)

u8 _buffersSegmentEnd[WEB_CFB_MEMORY_SIZE] __attribute__((aligned(64)));

static uintptr_t sWebCfbFramebuffers[2];
static uintptr_t sWebCfbEnd;

void SysCfb_Init(s32 n64dd) {
    uintptr_t memoryEnd = (uintptr_t)_buffersSegmentEnd + sizeof(_buffersSegmentEnd);
    u32 screenSize = SCREEN_WIDTH * SCREEN_HEIGHT;

    (void)n64dd;
    sWebCfbEnd = memoryEnd & ~(uintptr_t)0x3F;
    sWebCfbFramebuffers[0] = sWebCfbEnd - ((uintptr_t)screenSize * 4U);
    sWebCfbFramebuffers[1] = sWebCfbEnd - ((uintptr_t)screenSize * 2U);
    memset((void*)sWebCfbFramebuffers[0], 0, screenSize * 4U);
}

void SysCfb_Reset(void) {
    sWebCfbFramebuffers[0] = 0;
    sWebCfbFramebuffers[1] = 0;
    sWebCfbEnd = 0;
}

void* SysCfb_GetFbPtr(s32 index) {
    return (index >= 0 && index < 2) ? (void*)sWebCfbFramebuffers[index] : NULL;
}

void* SysCfb_GetFbEnd(void) {
    return (void*)sWebCfbEnd;
}

WEB_CFB_EXPORT uintptr_t WebCfb_GetHeapStart(void) {
    return (uintptr_t)_buffersSegmentEnd;
}

WEB_CFB_EXPORT uintptr_t WebCfb_GetFrameBuffer(s32 index) {
    return (index >= 0 && index < 2) ? sWebCfbFramebuffers[index] : 0;
}

WEB_CFB_EXPORT u32 WebCfb_GetFrameBufferByteLength(void) {
    return SCREEN_WIDTH * SCREEN_HEIGHT * 2U;
}
