#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "web/port/rsp_gbi_web.h"

typedef struct WebRspState {
    const Vtx* vertexCache[WEB_RSP_VERTEX_CACHE_SIZE];
    uintptr_t segments[NUM_SEGMENTS];
    u16 segmentMask;
    f32 modelViewStack[32][4][4];
    f32 projectionStack[4][4][4];
    s32 modelViewDepth;
    s32 projectionDepth;
    s32 hasMatrix;
    u32 geometryMode;
    u32 numLights;
    Light_t lights[8];
    Ambient_t ambient;
    u8 hasAmbient;
    u32 primitiveColor;
    u32 environmentColor;
    u32 fogColor;
    u32 combineMux0;
    u32 combineMux1;
    u8 hasPrimitiveColor;
    u8 hasEnvironmentColor;
    u8 hasFogColor;
    u8 hasCombine;
    u8 hasRdpFullSync;
    u16* colorImage;
    u32 colorImageWidth;
    s32 scissorLeft;
    s32 scissorTop;
    s32 scissorRight;
    s32 scissorBottom;
    WebRspVertex* output;
    s32 outputCapacity;
    s32 outputCount;
    s32 unsupportedCommands;
    s32 commandBudget;
} WebRspState;

static WebRspDiagnostics sWebRspLastDiagnostics;

void WebRsp_GetLastDiagnostics(WebRspDiagnostics* diagnostics) {
    if (diagnostics != NULL) {
        *diagnostics = sWebRspLastDiagnostics;
    }
}

static void WebRsp_SetIdentity(f32 matrix[4][4]) {
    s32 row;
    s32 column;

    for (row = 0; row < 4; row++) {
        for (column = 0; column < 4; column++) {
            matrix[row][column] = (row == column) ? 1.0f : 0.0f;
        }
    }
}

/*
 * Reconstruct Mtx using the exact split integer/fraction layout consumed by
 * the original Matrix_MtxToMtxF / guMtxL2F helpers.
 */
static void WebRsp_MtxToFloat(const Mtx* source, f32 output[4][4]) {
    const u32* integerWords = (const u32*)&source->m[0][0];
    const u32* fractionWords = (const u32*)&source->m[2][0];
    f32 values[16];
    s32 i;

    /*
     * Match libultra's guMtxL2F word reconstruction. Reading the 32-bit
     * packed words (rather than a u16 overlay) preserves the values written
     * by guMtxF2L on this little-endian WebAssembly target.
     */
    for (i = 0; i < 8; i++) {
        u32 first = (integerWords[i] & 0xFFFF0000U) | ((fractionWords[i] >> 16) & 0xFFFFU);
        u32 second = ((integerWords[i] << 16) & 0xFFFF0000U) | (fractionWords[i] & 0xFFFFU);

        values[i * 2] = (f32)((s32)first) * (1.0f / 65536.0f);
        values[i * 2 + 1] = (f32)((s32)second) * (1.0f / 65536.0f);
    }

    output[0][0] = values[0];
    output[0][1] = values[1];
    output[0][2] = values[2];
    output[0][3] = values[3];

    output[1][0] = values[4];
    output[1][1] = values[5];
    output[1][2] = values[6];
    output[1][3] = values[7];

    output[2][0] = values[8];
    output[2][1] = values[9];
    output[2][2] = values[10];
    output[2][3] = values[11];

    output[3][0] = values[12];
    output[3][1] = values[13];
    output[3][2] = values[14];
    output[3][3] = values[15];
}

static void WebRsp_MultiplyMatrix(const f32 left[4][4], const f32 right[4][4], f32 output[4][4]) {
    f32 result[4][4];
    s32 row;
    s32 column;
    s32 k;

    for (row = 0; row < 4; row++) {
        for (column = 0; column < 4; column++) {
            result[row][column] = 0.0f;
            for (k = 0; k < 4; k++) {
                result[row][column] += left[row][k] * right[k][column];
            }
        }
    }
    memcpy(output, result, sizeof(result));
}

static uintptr_t WebRsp_ResolveAddress(const WebRspState* state, u32 address) {
    u32 segment = address >> 24;
    u32 offset = address & 0x00FFFFFFU;

    if (segment < NUM_SEGMENTS && (state->segmentMask & (1U << segment)) != 0) {
        return state->segments[segment] + offset;
    }

    return (uintptr_t)address;
}

static void WebRsp_TransformPoint(const f32 matrix[4][4], const f32 source[4], f32 output[4]) {
    s32 row;
    s32 column;

    for (row = 0; row < 4; row++) {
        output[row] = 0.0f;
        for (column = 0; column < 4; column++) {
            output[row] += matrix[row][column] * source[column];
        }
    }
}

static u32 WebRsp_DecodeVertexIndex(u32 encodedIndex) {
    /* F3DEX_GBI_2 enables F3DEX_GBI in gbi.h; indices are multiplied by 2. */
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
        f32 inputPosition[4];
        f32 eyePosition[4];
        f32 clipPosition[4];

        if (indices[i] >= WEB_RSP_VERTEX_CACHE_SIZE) {
            return -4;
        }
        source = state->vertexCache[indices[i]];
        if (source == NULL) {
            return -4;
        }

        if (state->hasMatrix) {
            inputPosition[0] = (f32)source->v.ob[0];
            inputPosition[1] = (f32)source->v.ob[1];
            inputPosition[2] = (f32)source->v.ob[2];
            inputPosition[3] = 1.0f;

            WebRsp_TransformPoint(state->modelViewStack[state->modelViewDepth], inputPosition, eyePosition);
            WebRsp_TransformPoint(state->projectionStack[state->projectionDepth], eyePosition, clipPosition);

            if (clipPosition[3] != 0.0f) {
                clipPosition[0] /= clipPosition[3];
                clipPosition[1] /= clipPosition[3];
                clipPosition[2] /= clipPosition[3];
            }

            dest = &state->output[state->outputCount++];
            dest->x = clipPosition[0];
            dest->y = clipPosition[1];
            dest->z = clipPosition[2];
        } else {
            dest = &state->output[state->outputCount++];
            dest->x = (f32)source->v.ob[0] / 1024.0f;
            dest->y = (f32)source->v.ob[1] / 1024.0f;
            dest->z = (f32)source->v.ob[2] / 32768.0f;
        }

        dest->u = (f32)source->v.tc[0] / 32.0f;
        dest->v = (f32)source->v.tc[1] / 32.0f;

        if ((state->geometryMode & G_LIGHTING) != 0 && state->hasAmbient) {
            f32 normal[3] = {
                (f32)(s8)source->v.cn[0] / 127.0f,
                (f32)(s8)source->v.cn[1] / 127.0f,
                (f32)(s8)source->v.cn[2] / 127.0f
            };
            f32 transformed[3];
            f32 length;
            f32 red = (f32)state->ambient.col[0] / 255.0f;
            f32 green = (f32)state->ambient.col[1] / 255.0f;
            f32 blue = (f32)state->ambient.col[2] / 255.0f;
            u32 lightIndex;

            if (state->hasMatrix) {
                const f32 (*matrix)[4] = state->modelViewStack[state->modelViewDepth];
                transformed[0] = matrix[0][0] * normal[0] + matrix[0][1] * normal[1] + matrix[0][2] * normal[2];
                transformed[1] = matrix[1][0] * normal[0] + matrix[1][1] * normal[1] + matrix[1][2] * normal[2];
                transformed[2] = matrix[2][0] * normal[0] + matrix[2][1] * normal[1] + matrix[2][2] * normal[2];
                normal[0] = transformed[0];
                normal[1] = transformed[1];
                normal[2] = transformed[2];
            }

            length = normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2];
            if (length > 0.000001f) {
                f32 inverseLength = 1.0f / sqrtf(length);
                normal[0] *= inverseLength;
                normal[1] *= inverseLength;
                normal[2] *= inverseLength;
            }

            for (lightIndex = 0; lightIndex < state->numLights && lightIndex < 8; lightIndex++) {
                const Light_t* light = &state->lights[lightIndex];
                f32 lx = (f32)light->dir[0] / 127.0f;
                f32 ly = (f32)light->dir[1] / 127.0f;
                f32 lz = (f32)light->dir[2] / 127.0f;
                f32 intensity = normal[0] * lx + normal[1] * ly + normal[2] * lz;

                if (intensity > 0.0f) {
                    red += ((f32)light->col[0] / 255.0f) * intensity;
                    green += ((f32)light->col[1] / 255.0f) * intensity;
                    blue += ((f32)light->col[2] / 255.0f) * intensity;
                }
            }

            if (red > 1.0f) red = 1.0f;
            if (green > 1.0f) green = 1.0f;
            if (blue > 1.0f) blue = 1.0f;
            dest->r = red;
            dest->g = green;
            dest->b = blue;
        } else {
            dest->r = (f32)source->v.cn[0] / 255.0f;
            dest->g = (f32)source->v.cn[1] / 255.0f;
            dest->b = (f32)source->v.cn[2] / 255.0f;
        }
        dest->a = (f32)source->v.cn[3] / 255.0f;
    }

    return 0;
}

/*
 * First framebuffer backend slice: rasterize untextured, vertex-colored
 * triangles into the original 16-bit RGBA framebuffer format. Texture,
 * combiner, depth and clipping behavior still require their own RDP work.
 */
#define WEB_RSP_FRAMEBUFFER_WIDTH 320
#define WEB_RSP_FRAMEBUFFER_HEIGHT 240

static u8 WebRsp_ClampByte(f32 value) {
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;
    return (u8)(value * 255.0f + 0.5f);
}

static u16 WebRsp_PackRGBA5551(const WebRspVertex* vertex) {
    u16 red = (u16)(WebRsp_ClampByte(vertex->r) >> 3);
    u16 green = (u16)(WebRsp_ClampByte(vertex->g) >> 3);
    u16 blue = (u16)(WebRsp_ClampByte(vertex->b) >> 3);
    u16 alpha = (vertex->a >= 0.5f) ? 1 : 0;

    return (u16)((red << 11) | (green << 6) | (blue << 1) | alpha);
}

static void WebRsp_RasterizeTriangle(WebRspState* state, const WebRspVertex* a,
                                     const WebRspVertex* b, const WebRspVertex* c) {
    f32 x0, y0, x1, y1, x2, y2;
    f32 area;
    f32 minX, minY, maxX, maxY;
    s32 left, top, right, bottom;
    s32 x, y;

    if (state->colorImage == NULL || state->colorImageWidth == 0 ||
        state->colorImageWidth > 4096U) {
        return;
    }

    x0 = (a->x * 0.5f + 0.5f) * (f32)state->colorImageWidth;
    y0 = (0.5f - a->y * 0.5f) * (f32)WEB_RSP_FRAMEBUFFER_HEIGHT;
    x1 = (b->x * 0.5f + 0.5f) * (f32)state->colorImageWidth;
    y1 = (0.5f - b->y * 0.5f) * (f32)WEB_RSP_FRAMEBUFFER_HEIGHT;
    x2 = (c->x * 0.5f + 0.5f) * (f32)state->colorImageWidth;
    y2 = (0.5f - c->y * 0.5f) * (f32)WEB_RSP_FRAMEBUFFER_HEIGHT;

    area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (area > -0.0001f && area < 0.0001f) {
        return;
    }

    minX = x0;
    if (x1 < minX) minX = x1;
    if (x2 < minX) minX = x2;
    minY = y0;
    if (y1 < minY) minY = y1;
    if (y2 < minY) minY = y2;
    maxX = x0;
    if (x1 > maxX) maxX = x1;
    if (x2 > maxX) maxX = x2;
    maxY = y0;
    if (y1 > maxY) maxY = y1;
    if (y2 > maxY) maxY = y2;

    left = (s32)minX;
    top = (s32)minY;
    right = (s32)maxX + 1;
    bottom = (s32)maxY + 1;

    if (left < state->scissorLeft) left = state->scissorLeft;
    if (top < state->scissorTop) top = state->scissorTop;
    if (right > state->scissorRight) right = state->scissorRight;
    if (bottom > state->scissorBottom) bottom = state->scissorBottom;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > (s32)state->colorImageWidth) right = (s32)state->colorImageWidth;
    if (bottom > WEB_RSP_FRAMEBUFFER_HEIGHT) bottom = WEB_RSP_FRAMEBUFFER_HEIGHT;

    for (y = top; y < bottom; y++) {
        for (x = left; x < right; x++) {
            f32 px = (f32)x + 0.5f;
            f32 py = (f32)y + 0.5f;
            f32 wa = ((x1 - px) * (y2 - py) - (y1 - py) * (x2 - px)) / area;
            f32 wb = ((x2 - px) * (y0 - py) - (y2 - py) * (x0 - px)) / area;
            f32 wc = 1.0f - wa - wb;

            if (wa >= -0.0001f && wb >= -0.0001f && wc >= -0.0001f) {
                WebRspVertex pixel;
                pixel.r = wa * a->r + wb * b->r + wc * c->r;
                pixel.g = wa * a->g + wb * b->g + wc * c->g;
                pixel.b = wa * a->b + wb * b->b + wc * c->b;
                pixel.a = wa * a->a + wb * b->a + wc * c->a;
                state->colorImage[(size_t)y * state->colorImageWidth + (size_t)x] =
                    WebRsp_PackRGBA5551(&pixel);
            }
        }
    }
}

static s32 WebRsp_LoadMatrix(WebRspState* state, u32 commandWord, u32 matrixAddress) {
    const Mtx* source = (const Mtx*)WebRsp_ResolveAddress(state, matrixAddress);
    f32 incoming[4][4];
    u32 flags = (commandWord & 0xFF) ^ G_MTX_PUSH;
    s32 isProjection = (flags & G_MTX_PROJECTION) != 0;
    s32 load = (flags & G_MTX_LOAD) != 0;
    s32 push = (flags & G_MTX_PUSH) != 0;
    f32 (*current)[4];

    if (source == NULL) {
        return -9;
    }

    if (isProjection) {
        if (push) {
            if (state->projectionDepth + 1 >= 4) {
                return -10;
            }
            memcpy(state->projectionStack[state->projectionDepth + 1],
                   state->projectionStack[state->projectionDepth], sizeof(incoming));
            state->projectionDepth++;
        }
        current = state->projectionStack[state->projectionDepth];
    } else {
        if (push) {
            if (state->modelViewDepth + 1 >= 32) {
                return -10;
            }
            memcpy(state->modelViewStack[state->modelViewDepth + 1],
                   state->modelViewStack[state->modelViewDepth], sizeof(incoming));
            state->modelViewDepth++;
        }
        current = state->modelViewStack[state->modelViewDepth];
    }

    WebRsp_MtxToFloat(source, incoming);
    if (load) {
        memcpy(current, incoming, sizeof(incoming));
    } else {
        WebRsp_MultiplyMatrix(current, incoming, current);
    }

    state->hasMatrix = 1;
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

            case G_MTX:
                result = WebRsp_LoadMatrix(state, w0, w1);
                if (result < 0) {
                    return result;
                }
                break;

            case G_POPMTX: {
                u32 count = w1 / 64U;

                if (count == 0) {
                    count = 1;
                }
                while (count-- > 0) {
                    if (state->modelViewDepth <= 0) {
                        return -11;
                    }
                    state->modelViewDepth--;
                }
                state->hasMatrix = 1;
                break;
            }

            case G_GEOMETRYMODE:
                state->geometryMode &= w0 & 0x00FFFFFFU;
                state->geometryMode |= w1;
                break;

            case (u8)G_SETPRIMCOLOR:
                state->primitiveColor = w1;
                state->hasPrimitiveColor = 1;
                break;

            case (u8)G_SETENVCOLOR:
                state->environmentColor = w1;
                state->hasEnvironmentColor = 1;
                break;

            case (u8)G_SETFOGCOLOR:
                state->fogColor = w1;
                state->hasFogColor = 1;
                break;

            case (u8)G_SETCOMBINE:
                state->combineMux0 = w0 & 0x00FFFFFFU;
                state->combineMux1 = w1;
                state->hasCombine = 1;
                state->unsupportedCommands++;
                break;

            case (u8)G_SETCIMG: {
                u32 format = (w0 >> 21) & 7U;
                u32 size = (w0 >> 19) & 3U;

                state->colorImageWidth = (w0 & 0x0FFFU) + 1U;
                if (format == G_IM_FMT_RGBA && size == G_IM_SIZ_16b) {
                    state->colorImage = (u16*)WebRsp_ResolveAddress(state, w1);
                } else {
                    state->colorImage = NULL;
                    state->unsupportedCommands++;
                }
                break;
            }

            case (u8)G_SETSCISSOR:
                state->scissorLeft = (s32)((w0 >> 12) & 0x0FFFU) / 4;
                state->scissorTop = (s32)(w0 & 0x0FFFU) / 4;
                state->scissorRight = (s32)((w1 >> 12) & 0x0FFFU) / 4;
                state->scissorBottom = (s32)(w1 & 0x0FFFU) / 4;
                break;

            case (u8)G_RDPFULLSYNC:
                state->hasRdpFullSync = 1;
                break;

            case (u8)G_RDPSETOTHERMODE:
                state->unsupportedCommands++;
                break;

            case G_MOVEMEM: {
                u32 index = w0 & 0xFFU;
                u32 offset = ((w0 >> 8) & 0xFFU) * 8U;
                const u8* source = (const u8*)WebRsp_ResolveAddress(state, w1);

                if (index == G_MV_LIGHT && source != NULL && offset >= 48U && ((offset - 48U) % 24U) == 0) {
                    u32 lightSlot = (offset - 48U) / 24U;

                    if (lightSlot < state->numLights && lightSlot < 8) {
                        memcpy(&state->lights[lightSlot], source, sizeof(Light_t));
                    } else if (lightSlot == state->numLights && lightSlot <= 8) {
                        memcpy(&state->ambient, source, sizeof(Ambient_t));
                        state->hasAmbient = 1;
                    } else {
                        state->unsupportedCommands++;
                    }
                } else {
                    state->unsupportedCommands++;
                }
                break;
            }

            case G_MOVEWORD: {
                u32 index = (w0 >> 16) & 0xFFU;
                u32 offset = w0 & 0xFFFFU;

                if (index == G_MW_SEGMENT && (offset & 3U) == 0 && offset / 4U < NUM_SEGMENTS) {
                    u32 segment = offset / 4U;
                    state->segments[segment] = (uintptr_t)w1;
                    state->segmentMask |= (u16)(1U << segment);
                } else if (index == G_MW_NUMLIGHT && offset == G_MWO_NUMLIGHT) {
                    state->numLights = w1 / 24U;
                    if (state->numLights > 8) {
                        state->numLights = 8;
                    }
                } else {
                    state->unsupportedCommands++;
                }
                break;
            }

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

                source = (const Vtx*)WebRsp_ResolveAddress(state, w1);
                if (source == NULL) {
                    return -7;
                }

                for (i = 0; i < count; i++) {
                    state->vertexCache[vertexStart + (s32)i] = &source[i];
                }
                break;
            }

            case G_TRI1: {
                s32 firstVertex = state->outputCount;
                result = WebRsp_EmitTriangle(state, w0 & 0x00FFFFFF);
                if (result != 0) {
                    return result;
                }
                WebRsp_RasterizeTriangle(state, &state->output[firstVertex],
                                         &state->output[firstVertex + 1],
                                         &state->output[firstVertex + 2]);
                break;
            }

#if defined(G_TRI2)
            case G_TRI2: {
                s32 firstVertex = state->outputCount;
                result = WebRsp_EmitTriangle(state, w0 & 0x00FFFFFF);
                if (result != 0) {
                    return result;
                }
                WebRsp_RasterizeTriangle(state, &state->output[firstVertex],
                                         &state->output[firstVertex + 1],
                                         &state->output[firstVertex + 2]);
                firstVertex = state->outputCount;
                result = WebRsp_EmitTriangle(state, w1);
                if (result != 0) {
                    return result;
                }
                WebRsp_RasterizeTriangle(state, &state->output[firstVertex],
                                         &state->output[firstVertex + 1],
                                         &state->output[firstVertex + 2]);
                break;
            }
#endif

            case G_DL: {
                const Gfx* child = (const Gfx*)WebRsp_ResolveAddress(state, w1);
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

            case G_ENDDL:
                return 0;

            default:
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

    WebRsp_SetIdentity(state.modelViewStack[0]);
    WebRsp_SetIdentity(state.projectionStack[0]);
    state.scissorLeft = 0;
    state.scissorTop = 0;
    state.scissorRight = WEB_RSP_FRAMEBUFFER_WIDTH;
    state.scissorBottom = WEB_RSP_FRAMEBUFFER_HEIGHT;
    state.output = output;
    state.outputCapacity = outputCapacity;
    state.commandBudget = 100000;
    result = WebRsp_RunList(&state, displayList, 0);

    sWebRspLastDiagnostics.geometryMode = state.geometryMode;
    sWebRspLastDiagnostics.numLights = state.numLights;
    sWebRspLastDiagnostics.primitiveColor = state.primitiveColor;
    sWebRspLastDiagnostics.environmentColor = state.environmentColor;
    sWebRspLastDiagnostics.fogColor = state.fogColor;
    sWebRspLastDiagnostics.combineMux0 = state.combineMux0;
    sWebRspLastDiagnostics.combineMux1 = state.combineMux1;
    sWebRspLastDiagnostics.unsupportedCommands = (u32)state.unsupportedCommands;
    sWebRspLastDiagnostics.hasPrimitiveColor = state.hasPrimitiveColor;
    sWebRspLastDiagnostics.hasEnvironmentColor = state.hasEnvironmentColor;
    sWebRspLastDiagnostics.hasFogColor = state.hasFogColor;
    sWebRspLastDiagnostics.hasCombine = state.hasCombine;
    sWebRspLastDiagnostics.hasRdpFullSync = state.hasRdpFullSync;

    if (unsupportedCommands != NULL) {
        *unsupportedCommands = state.unsupportedCommands;
    }

    return (result < 0) ? result : state.outputCount;
}
