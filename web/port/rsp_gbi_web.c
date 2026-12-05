#include <stddef.h>
#include <stdint.h>

#include "web/port/rsp_gbi_web.h"

typedef struct WebRspState {
    const Vtx* vertexCache[WEB_RSP_VERTEX_CACHE_SIZE];
    WebRspVertex* output;
    s32 outputCapacity;
    s32 outputCount;
    s32 unsupportedCommands;
    s32 commandBudget;
} WebRspState;

static u32 WebRsp_DecodeVertexIndex(u32 encodedIndex) {
    /*
     * The repository's F3DEX_GBI_2 header also enables F3DEX_GBI, whose
     * __gsSP1Triangle_w1f macro stores each vertex-cache index multiplied by 2.
     */
    return encodedIndex / 2U;
}

static s32 WebRsp_EmitTriangle(WebRspState* state, u32 packedIndices) {
    u32 index0 = WebRsp_DecodeVertexIndex((packedIndices >> 16) & 0xFF);
    u32 index1 = WebRsp_DecodeVertexIndex((packedIndices >> 8) & 0xFF);
    u32 index2 = WebRsp_DecodeVertexIndex(packedIndices & 0xFF);
    u32 indices[3] = { index0, index1, index2 };
    s32 i;

    if (state->outputCount + 3 > state->outputCapacity) {
        return -2;
    }

    for (i = 0; i < 3; i++) {
        const Vtx* source;
        WebRspVertex* dest;

        if (indices[i] >= WEB_RSP_VERTEX_CACHE_SIZE) {
            return -4;
        }
        source = state->vertexCache[indices[i]];
        if (source == NULL) {
            return -4;
        }

        dest = &state->output[state->outputCount++];
        dest->x = (f32)source->v.ob[0] / 1024.0f;
        dest->y = (f32)source->v.ob[1] / 1024.0f;
        dest->z = (f32)source->v.ob[2] / 32768.0f;
        dest->r = (f32)source->v.cn[0] / 255.0f;
        dest->g = (f32)source->v.cn[1] / 255.0f;
        dest->b = (f32)source->v.cn[2] / 255.0f;
        dest->a = (f32)source->v.cn[3] / 255.0f;
    }

    return 0;
}

static s32 WebRsp_RunList(WebRspState* state, const Gfx* displayList, s32 depth) {
    const Gfx* command = displayList;

    if (displayList == NULL) {
        return -1;
    }
    if (depth >= WEB_RSP_MAX_CALL_DEPTH) {
        return -3;
    }

    for (;;) {
        u32 w0;
        u32 w1;
        u32 opcode;
        s32 result = 0;

        if (state->commandBudget-- <= 0) {
            return -5;
        }

        w0 = command->words.w0;
        w1 = command->words.w1;
        opcode = w0 >> 24;
        command++;

        switch (opcode) {
            case G_SPNOOP:
                break;

            case G_VTX: {
                u32 count = (w0 >> 12) & 0xFF;
                u32 vertexEnd = (w0 >> 1) & 0x7F;
                s32 vertexStart;
                const Vtx* source;
                u32 i;

                if (count > WEB_RSP_VERTEX_CACHE_SIZE || vertexEnd < count) {
                    return -6;
                }

                vertexStart = (s32)(vertexEnd - count);
                if (vertexStart < 0 || vertexStart + (s32)count > WEB_RSP_VERTEX_CACHE_SIZE) {
                    return -6;
                }

                source = (const Vtx*)(uintptr_t)w1;
                if (source == NULL) {
                    return -7;
                }

                for (i = 0; i < count; i++) {
                    state->vertexCache[vertexStart + (s32)i] = &source[i];
                }
                break;
            }

            case (u8)G_TRI1:
                result = WebRsp_EmitTriangle(state, w0 & 0x00FFFFFF);
                if (result != 0) {
                    return result;
                }
                break;

#if defined(G_TRI2)
            case (u8)G_TRI2:
                result = WebRsp_EmitTriangle(state, w0 & 0x00FFFFFF);
                if (result == 0) {
                    result = WebRsp_EmitTriangle(state, w1);
                }
                if (result != 0) {
                    return result;
                }
                break;
#endif

            case G_DL: {
                const Gfx* child = (const Gfx*)(uintptr_t)w1;
                u32 push = (w0 >> 16) & 0xFF;

                if (child == NULL) {
                    return -8;
                }

                result = WebRsp_RunList(state, child, depth + 1);
                if (result < 0) {
                    return result;
                }

                if (push == G_DL_NOPUSH) {
                    return 0;
                }
                break;
            }

            case (u8)G_ENDDL:
                return 0;

            default:
                /*
                 * Keep running for this first geometry-only stage so the
                 * decoder can report how much of a real list is not handled.
                 */
                state->unsupportedCommands++;
                break;
        }
    }
}

s32 WebRsp_RunDisplayList(const Gfx* displayList, WebRspVertex* output, s32 outputCapacity,
                          s32* unsupportedCommands) {
    WebRspState state = { 0 };
    s32 result;

    if (displayList == NULL || output == NULL || outputCapacity < 0) {
        return -1;
    }

    state.output = output;
    state.outputCapacity = outputCapacity;
    state.commandBudget = 100000;
    result = WebRsp_RunList(&state, displayList, 0);

    if (unsupportedCommands != NULL) {
        *unsupportedCommands = state.unsupportedCommands;
    }

    return (result < 0) ? result : state.outputCount;
}
