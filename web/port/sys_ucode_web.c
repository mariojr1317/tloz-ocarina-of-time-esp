#include <stddef.h>

#include "sys_ucode.h"

/*
 * The browser backend executes supported GBI/F3DEX display-list commands in
 * software (web/port/rsp_gbi_web.c). It does not load a console RSP binary.
 */
u64* SysUcode_GetUCodeBoot(void) {
    return NULL;
}

size_t SysUcode_GetUCodeBootSize(void) {
    return 0;
}

u64* SysUcode_GetUCode(void) {
    return NULL;
}

u64* SysUcode_GetUCodeData(void) {
    return NULL;
}
